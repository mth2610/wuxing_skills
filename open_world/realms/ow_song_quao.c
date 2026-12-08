// open_world/realms/ow_song_quao.c
// Data-driven Open-World configuration for Song Quao Valley (Thuy / Moc Realms).
#include "open_world/realms/ow_song_quao.h"
#include "open_world/ow_cultivation.h"
#include "open_world/ow_story.h"
#include "skills/vo_hoc/vo_hoc_codex.h"

static const OWRealmDef kSongQuaoWaterRealm = {
    .realmId         = 1,
    .realmNameVN     = "Thanh Mộc Cốc — Sông Quao",
    .hubNameVN       = "Bạch Khê Thôn [An Toàn]",
    .recommendedRealm = CULT_PHAM_NHAN,
    .monsterHpScale  = 0.85f,
    .monsterDmgScale = 0.80f,
    .settlementKind  = OW_SETTLEMENT_BACH_KHE_VILLAGE,
    .scaleWithMap    = true,
    .safeCenter      = { 94.15f, 0.0f, 150.0f },
    .safeRadius      = 22.0f,
    .daTauNpcPos     = { 95.0f,  0.0f, 140.5f },
    .alchemistPos    = { 101.5f, 0.0f, 146.5f },
    .stelePos        = { 88.5f,  0.0f, 154.0f },
    .altarPos        = { 122.0f, 0.0f, 178.0f },
    .duelBannerPos   = { 108.0f, 0.0f, 165.0f },
    .waystonePos     = { 104.5f, 0.0f, 159.0f },
    .defaultStartPos = { 94.15f, 0.0f, 150.0f },
    .dunesCenter     = { 118.0f, 0.0f, 175.0f },
    .canyonCenter    = { 148.0f, 0.0f, 212.0f },
    .badlandsCenter  = { 110.0f, 0.0f, 92.0f  },
    .zoneCount = 4,
    .zones = {
        { { 94.15f, 0.0f, 150.0f }, 22.0f, "Bạch Khê Thôn [An Toàn]" },
        { { 118.0f, 0.0f, 175.0f }, 28.0f, "Đồi Cỏ Rừng Trúc [Luyện Khí]" },
        { { 148.0f, 0.0f, 212.0f }, 36.0f, "Hồ Sông Quao [Hậu Thiên]" },
        { { 110.0f, 0.0f, 92.0f  }, 38.0f, "Thung Lũng Thượng Nguồn [Mộc Linh]" }
    },
    .nodeCount = 10,
    .nodes = {
        { OW_NODE_HERB, 102.0f, 156.0f, true },
        { OW_NODE_HERB, 86.0f,  144.0f, true },
        { OW_NODE_HERB, 134.0f, 196.0f, true },
        { OW_NODE_HERB, 158.0f, 224.0f, true },
        { OW_NODE_ORE_VEIN, 122.0f, 166.0f, true },
        { OW_NODE_ORE_VEIN, 108.0f, 104.0f, true },
        { OW_NODE_ORE_VEIN, 95.0f,  84.0f,  true },
        { OW_NODE_BURIED_CHEST, 142.0f, 205.0f, true },
        { OW_NODE_BURIED_CHEST, 114.0f, 96.0f,  true },
        { OW_NODE_GOLDEN_RELIC_CHEST, 126.0f, 64.0f, true }
    },
    .windSurgeCount = 4,
    .windSurges = {
        { 108.0f, 0.0f, 165.0f },
        { 138.0f, 0.0f, 196.0f },
        { 106.0f, 0.0f, 122.0f },
        { 118.0f, 0.0f, 78.0f  }
    },
    .campCount = 5,
    .camps = {
        { { 118.0f, 0.0f, 176.0f }, 5, 0, MONSTER_SWARM_MELEE },
        { { 148.0f, 0.0f, 212.0f }, 4, 0, MONSTER_RANGED_CASTER },
        { { 108.0f, 0.0f, 108.0f }, 5, 0, MONSTER_LEAPER },
        { { 114.0f, 0.0f, 82.0f  }, 2, 0, MONSTER_ELITE_GUARD },
        { { 128.0f, 0.0f, 154.0f }, 5, 0, MONSTER_AVIAN_CROW }
    },
    .hordeZoneCount = 6,
    .hordeZones = {
        { { 126.0f, 0.0f, 182.0f }, 18.0f, 1, 16, 36, 4.8f, 8, 0.14f, 0.08f, 0 },
        { { 144.0f, 0.0f, 204.0f }, 22.0f, 1, 22, 46, 4.2f, 10, 0.20f, 0.14f, 1 },
        { { 158.0f, 0.0f, 228.0f }, 20.0f, 1, 22, 46, 4.2f, 10, 0.18f, 0.16f, 1 },
        { { 108.0f, 0.0f, 112.0f }, 22.0f, 1, 24, 52, 3.8f, 12, 0.22f, 0.14f, 1 },
        { { 112.0f, 0.0f, 82.0f  }, 24.0f, 1, 28, 60, 3.6f, 14, 0.26f, 0.16f, 2 },
        { { 72.0f,  0.0f, 185.0f }, 20.0f, 1, 18, 40, 4.4f, 8, 0.16f, 0.12f, 1 }
    },
    .linhMachCount = 3,
    .linhMachs = {
        { { 82.0f,  0.0f, 144.0f }, 4.5f, 1, 1, "Bạch Khê Linh Mạch (Gốc Đào)" },
        { { 148.0f, 0.0f, 206.0f }, 4.8f, 0, 2, "Hồ Sông Quao Linh Tuyền" },
        { { 104.0f, 0.0f, 104.0f }, 4.8f, 1, 3, "Thượng Nguồn Cổ Mạch" }
    },
    .steleCount = 3,
    .martialSteles = {
        {
            .pos = { 126.0f, 0.0f, 182.0f }, .element = 1, .poiBit = 10,
            .titleVN = "Cổ Bi Rừng Trúc — Tồi Tâm Chưởng",
            .inscriptionVN = "Thanh Mộc Đường tiền bối khắc lưu: 'Đoạn mạch không ở lực nặng mà ở nhịp kình thấm sâu; dẫn mộc khí nuôi thân, đánh lâu tất thắng'.",
            .unlockSkillName = "TTC_DAN_CAN_CHUONG",
            .unlockSkillName2 = "TTC_HOANH_MACH_CHUONG",
            .unlockTamPhapId = TP_MOC_SINH_HOI_XUAN,
            .grantSetScroll = VH_SET_TOI_TAM_CHUONG, .unlockLoreId = 4, .grantQi = 55u
        },
        {
            .pos = { 154.0f, 0.0f, 218.0f }, .element = 1, .poiBit = 11,
            .titleVN = "Bia Cổ Bờ Hồ — Thủ Mạch Hộ Tâm",
            .inscriptionVN = "Khắc họa thế thủ Thanh Mộc Đường: thu kình về đan điền hóa thành mộc thuẫn hộ thể, phản chấn kẻ địch lao tới.",
            .unlockSkillName = "TTC_THU_MACH_HO_TAM",
            .unlockSkillName2 = NULL,
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_TOI_TAM_CHUONG, .unlockLoreId = -1, .grantQi = 45u
        },
        {
            .pos = { 70.0f, 0.0f, 188.0f }, .element = 1, .poiBit = 12,
            .titleVN = "Bia Ẩn Độc Cốc — Ngũ Độc Tàn Thiên",
            .inscriptionVN = "Bia đá đen rêu phủ ghi lại kỳ công cấm địa: 'Xà Ảnh Độc Chưởng — xuất chưởng như rắn lượn, lấy độc công độc'.",
            .unlockSkillName = "NDTC_XA_ANH_DOC_CHUONG",
            .unlockSkillName2 = "NDTC_BICH_DOC_HO_THAN",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_NGU_DOC_THAN_CHUONG, .unlockLoreId = -1, .grantQi = 60u
        }
    },
    .npcCount = 5,
    .npcs = {
        {
            .npcId = NPC_TRAN_MOC_BA, .nameVN = "Trần Mộc Bá", .titleVN = "Lão Tiều Phu Bạch Khê",
            .role = OW_NPC_ROLE_STORY_MENTOR, .look = OW_NPC_LOOK_ELDER_WOOD,
            .pos = { 90.0f, 0.0f, 146.5f }, .yawDeg = 35.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Hành tẩu giang hồ nhớ giữ vững đạo tâm. Nội công sâu dày rồi hãy tiến sâu vào các vùng hung hiểm!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_A_THANH, .nameVN = "A Thanh", .titleVN = "Y Nữ Bạch Khê Thôn",
            .role = OW_NPC_ROLE_VILLAGER, .look = OW_NPC_LOOK_HERBALIST_F,
            .pos = { 99.5f, 0.0f, 149.5f }, .yawDeg = -45.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Nếu bị thương nhớ về Bạch Khê Thôn nghỉ ngơi hoặc uống Hồi Sinh Đan [R] nhé!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_DATAU, .nameVN = "Sứ Giả Dã Tẩu", .titleVN = "Giang Hồ Bách Hiểu Sinh",
            .role = OW_NPC_ROLE_DATAU, .look = OW_NPC_LOOK_DATAU_SAGE,
            .pos = { 95.0f, 0.0f, 140.5f }, .yawDeg = 10.0f, .requireStoryFlag = SFLAG_DATAU_UNLOCKED,
            .ambientLineVN = "Muốn kiếm thêm ngân lượng và linh thạch? Nhận ủy thác của lão phu đi!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_ALCHEMIST, .nameVN = "Lão Dược Sư", .titleVN = "Luyện Đan Sư Bạch Khê",
            .role = OW_NPC_ROLE_ALCHEMIST, .look = OW_NPC_LOOK_ALCHEMIST,
            .pos = { 101.5f, 0.0f, 146.5f }, .yawDeg = -30.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Linh thảo hái được đem tới đây, lão phu giúp ngươi luyện Hồi Sinh Đan và Tụ Khí Đan!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_WAYSTONE, .nameVN = "Dịch Trạm Sứ", .titleVN = "Ngũ Hành Dịch Trạm",
            .role = OW_NPC_ROLE_WAYSTONE, .look = OW_NPC_LOOK_WAYSTONE_COURIER,
            .pos = { 103.5f, 0.0f, 158.0f }, .yawDeg = -60.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Đường đi khắp Ngũ Hành rộng mở — chỉ cần ngươi sẵn sàng khởi hành!",
            .teachSkillName = NULL, .teachMinRealm = 0
        }
    },
    .weatherProfileCount = 2,
    .weatherProfiles = {
        {
            .type = OW_WEATHER_CLEAR, .name = "Nắng Sớm Thảo Nguyên",
            .startBanner = "GIÓ THUNG LŨNG THỔI NHẸ — DẠO CẢNH & LUYỆN VÕ",
            .defaultDurationSec = 70.0f, .atmoMode = ATMO_MODE_SPIRIT_SPARKS,
            .windDirection = { 0.80f, 0.60f }, .windSpeedMps = 3.2f, .windTurbulence = 0.25f,
            .accentColor = { 135, 225, 245, 255 }, .xpMultiplier = 1.0f
        },
        {
            .type = OW_WEATHER_SPIRIT_PHENOM, .name = "Linh Khí Sông Quao",
            .startBanner = "LINH KHÍ TỤ HỘI! x1.5 EXP VÕ HỌC & +15% TỐC CHẠY!",
            .defaultDurationSec = 50.0f, .atmoMode = ATMO_MODE_SPIRIT_SPARKS,
            .windDirection = { 0.70f, 0.70f }, .windSpeedMps = 6.5f, .windTurbulence = 0.45f,
            .accentColor = { 115, 245, 210, 255 }, .moveSpeedBonus = 0.15f, .xpMultiplier = 1.50f,
            .spawnSpiritOrbs = true
        }
    },
    .spawnerPresetCount = 4,
    .spawnerPresets = {
        { "NHA BAY THUY YEU (36 QUAI)", "TE DAN NHA BAY THUY YEU!", OW_SPAWN_MONSTER_PACK, MONSTER_SWARM_MELEE, 36, 0, 0 },
        { "TRIEU HOI SONG YEU (80 QUAI)", "80 QUAI TRAN RA KHAP THAO NGUYEN!", OW_SPAWN_MONSTER_PACK, MONSTER_SWARM_MELEE, 80, 0, 0 },
        { "GOI BOSS MOC LINH CO THU", "MOC LINH CO THU THUC TINH!", OW_SPAWN_WORLD_BOSS, MONSTER_ELITE_GUARD, 1, 1, 1 },
        { "MOI CAO THU TY THI (1v1)", "CAO THU GIANG HO NHAP LOI DAI!", OW_SPAWN_AI_RIVAL_SPAR, MONSTER_SWARM_MELEE, 1, 0, 0 }
    },
    .pvpConfig = {
        .sparRingRadius = 12.0f, .sparRewardGold = 60, .sparRewardSkillXp = 60,
        .slaughterDmgBonus = 0.08f, .slaughterSpeedBonus = 0.15f, .bountyInfamyThreshold = 2
    }
};

static OWRealmDef s_woodRealmCache = { 0 };

const OWRealmDef *OWRealm_GetSongQuao(int realmId) {
    if (realmId == 1) {
        s_woodRealmCache = kSongQuaoWaterRealm;
        s_woodRealmCache.realmId = 1;
        for (int i = 0; i < s_woodRealmCache.campCount; i++) s_woodRealmCache.camps[i].element = 1;
        for (int i = 0; i < s_woodRealmCache.hordeZoneCount; i++) s_woodRealmCache.hordeZones[i].element = 1;
        return &s_woodRealmCache;
    }
    return &kSongQuaoWaterRealm;
}

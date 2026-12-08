// open_world/realms/ow_wuxing_realms.c
// Data-driven Open-World configurations for Mau Son (Thuy), Ly Son (Hoa), and Phu Quoc (Kim).
#include "open_world/realms/ow_wuxing_realms.h"
#include "open_world/ow_cultivation.h"
#include "open_world/ow_story.h"
#include "skills/vo_hoc/vo_hoc_codex.h"

static const OWRealmDef kMauSonWaterRealm = {
    .realmId         = 0,
    .realmNameVN     = "Hàn Đàm Mẫu Sơn",
    .hubNameVN       = "Hàn Đàm Trà Quán [An Toàn]",
    .recommendedRealm = CULT_TIEN_THIEN,
    .monsterHpScale  = 1.50f,
    .monsterDmgScale = 1.35f,
    .settlementKind  = OW_SETTLEMENT_MOUNTAIN_PAVILION,
    .scaleWithMap    = true,
    .safeCenter      = { 135.0f, 0.0f, 112.5f },
    .safeRadius      = 18.0f,
    .daTauNpcPos     = { 131.5f, 0.0f, 108.5f },
    .alchemistPos    = { 138.5f, 0.0f, 109.5f },
    .stelePos        = { 129.0f, 0.0f, 116.5f },
    .altarPos        = { 164.0f, 0.0f, 136.0f },
    .duelBannerPos   = { 149.0f, 0.0f, 124.0f },
    .waystonePos     = { 136.0f, 0.0f, 122.0f },
    .defaultStartPos = { 135.0f, 0.0f, 112.5f },
    .dunesCenter     = { 164.0f, 0.0f, 136.0f },
    .canyonCenter    = { 105.0f, 0.0f, 148.0f },
    .badlandsCenter  = { 172.0f, 0.0f, 76.0f  },
    .zoneCount = 4,
    .zones = {
        { { 135.0f, 0.0f, 112.5f }, 18.0f, "Hàn Đàm Mẫu Sơn [An Toàn]" },
        { { 164.0f, 0.0f, 136.0f }, 28.0f, "Triền Băng Tuyết [Tân Thủ]" },
        { { 105.0f, 0.0f, 148.0f }, 36.0f, "Hồ Thiên Sơn [Giang Hồ]" },
        { { 172.0f, 0.0f, 76.0f  }, 38.0f, "Đỉnh Băng Phong [Hung Hiểm]" }
    },
    .nodeCount = 10,
    .nodes = {
        { OW_NODE_HERB, 142.0f, 118.0f, true },
        { OW_NODE_HERB, 126.0f, 106.0f, true },
        { OW_NODE_HERB, 158.0f, 132.0f, true },
        { OW_NODE_HERB, 112.0f, 144.0f, true },
        { OW_NODE_ORE_VEIN, 168.0f, 142.0f, true },
        { OW_NODE_ORE_VEIN, 102.0f, 154.0f, true },
        { OW_NODE_ORE_VEIN, 166.0f, 84.0f,  true },
        { OW_NODE_BURIED_CHEST, 116.0f, 152.0f, true },
        { OW_NODE_BURIED_CHEST, 160.0f, 92.0f,  true },
        { OW_NODE_GOLDEN_RELIC_CHEST, 178.0f, 72.0f, true }
    },
    .windSurgeCount = 4,
    .windSurges = {
        { 150.0f, 0.0f, 124.0f },
        { 120.0f, 0.0f, 132.0f },
        { 156.0f, 0.0f, 96.0f  },
        { 170.0f, 0.0f, 78.0f  }
    },
    .campCount = 5,
    .camps = {
        { { 164.0f, 0.0f, 136.0f }, 5, 0, MONSTER_SWARM_MELEE },
        { { 105.0f, 0.0f, 148.0f }, 4, 0, MONSTER_RANGED_CASTER },
        { { 158.0f, 0.0f, 92.0f  }, 5, 0, MONSTER_LEAPER },
        { { 172.0f, 0.0f, 76.0f  }, 2, 0, MONSTER_ELITE_GUARD },
        { { 146.0f, 0.0f, 122.0f }, 5, 0, MONSTER_AVIAN_CROW }
    },
    .hordeZoneCount = 6,
    .hordeZones = {
        { { 164.0f, 0.0f, 136.0f }, 18.0f, 0, 22, 48, 4.4f, 10, 0.16f, 0.10f, 0 },
        { { 105.0f, 0.0f, 148.0f }, 22.0f, 0, 28, 60, 3.9f, 12, 0.22f, 0.16f, 1 },
        { { 184.0f, 0.0f, 146.0f }, 20.0f, 0, 26, 56, 4.0f, 12, 0.20f, 0.18f, 1 },
        { { 158.0f, 0.0f, 92.0f  }, 22.0f, 0, 30, 64, 3.6f, 14, 0.25f, 0.15f, 1 },
        { { 172.0f, 0.0f, 76.0f  }, 24.0f, 0, 34, 72, 3.4f, 16, 0.28f, 0.18f, 2 },
        { { 96.0f,  0.0f, 98.0f  }, 20.0f, 0, 24, 52, 4.2f, 10, 0.18f, 0.14f, 1 }
    },
    .linhMachCount = 2,
    .linhMachs = {
        { { 127.0f, 0.0f, 106.0f }, 4.6f, 0, 30, "Hàn Đàm Băng Mạch" },
        { { 108.0f, 0.0f, 144.0f }, 4.8f, 0, 31, "Hồ Thiên Sơn Linh Mạch" }
    },
    .steleCount = 3,
    .martialSteles = {
        {
            .pos = { 102.0f, 0.0f, 152.0f }, .element = 0, .poiBit = 32,
            .titleVN = "Cổ Bi Hàn Băng — Thủy Triều Quyền",
            .inscriptionVN = "Sóng nước gặp cứng hóa nhu, gặp lạnh hóa băng: lĩnh hội Nghịch Lưu Cầm Nã và Hàn Uyên Quyền Toản.",
            .unlockSkillName = "TTQP_NGHICH_LUU_CAM_NA",
            .unlockSkillName2 = "TTQP_HAN_UYEN_QUYEN_TOAN",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_THUY_TRIEU_QUYEN_PHAP, .unlockLoreId = 9, .grantQi = 85u
        },
        {
            .pos = { 170.0f, 0.0f, 80.0f }, .element = 0, .poiBit = 33,
            .titleVN = "Bia Đỉnh Băng Phong — Nộ Hải Long Quyền",
            .inscriptionVN = "Tuyệt kỹ tối thượng của Thủy Triều Quyền Pháp: tụ ba tầng Triều Ấn bộc phát kình lực phá băng.",
            .unlockSkillName = "TTQP_NO_HAI_LONG_QUYEN",
            .unlockSkillName2 = "TTQP_TRIEU_TICH_LINH_TUYEN",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_THUY_TRIEU_QUYEN_PHAP, .unlockLoreId = -1, .grantQi = 100u
        },
        {
            .pos = { 94.0f, 0.0f, 96.0f }, .element = 1, .poiBit = 34,
            .titleVN = "Hàn Độc Cổ Bi — Ngũ Độc Thần Chưởng",
            .inscriptionVN = "Mảnh bia ghi chép phương pháp vận hành Ngô Công Liên Chưởng và Thiềm Thử Phệ Tâm trong băng tuyết.",
            .unlockSkillName = "NDTC_NGO_CONG_LIEN_CHUONG",
            .unlockSkillName2 = "NDTC_THIEM_THU_PHE_TAM",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_NGU_DOC_THAN_CHUONG, .unlockLoreId = -1, .grantQi = 90u
        }
    },
    .npcCount = 4,
    .npcs = {
        {
            .npcId = NPC_HAN_SUONG, .nameVN = "Hàn Sương Cô Nương", .titleVN = "Hàn Thủy Các Chủ",
            .role = OW_NPC_ROLE_STORY_MENTOR, .look = OW_NPC_LOOK_WATER_MASTER_F,
            .pos = { 134.0f, 0.0f, 108.0f }, .yawDeg = 20.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Tâm tĩnh như mặt hồ Mẫu Sơn thì kình lực mới thông suốt không tạp niệm.",
            .teachSkillName = "TTQP_PHA_LANG_QUYEN", .teachMinRealm = CULT_HAU_THIEN
        },
        {
            .npcId = NPC_DATAU, .nameVN = "Sứ Giả Dã Tẩu", .titleVN = "Giang Hồ Bách Hiểu Sinh",
            .role = OW_NPC_ROLE_DATAU, .look = OW_NPC_LOOK_DATAU_SAGE,
            .pos = { 131.5f, 0.0f, 108.5f }, .yawDeg = 35.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Tuyết Mẫu Sơn lạnh thấu xương, nhưng thưởng Dã Tẩu ở đây hậu hĩnh gấp bội!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_ALCHEMIST, .nameVN = "Luyện Đan Sư", .titleVN = "Hàn Đàm Dược Phòng",
            .role = OW_NPC_ROLE_ALCHEMIST, .look = OW_NPC_LOOK_ALCHEMIST,
            .pos = { 138.5f, 0.0f, 109.5f }, .yawDeg = -25.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Cần Tụ Khí Đan hay Hồi Sinh Đan để chống hàn khí không?",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_WAYSTONE, .nameVN = "Dịch Trạm Sứ", .titleVN = "Ngũ Hành Dịch Trạm",
            .role = OW_NPC_ROLE_WAYSTONE, .look = OW_NPC_LOOK_WAYSTONE_COURIER,
            .pos = { 136.0f, 0.0f, 121.0f }, .yawDeg = 160.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Bất cứ lúc nào muốn xuống núi, cứ tìm ta tại Dịch Trạm!",
            .teachSkillName = NULL, .teachMinRealm = 0
        }
    },
    .weatherProfileCount = 2,
    .weatherProfiles = {
        {
            .type = OW_WEATHER_CLEAR, .name = "Sương Tuyết Mẫu Sơn",
            .startBanner = "HÀN KHÍ MẪU SƠN — BĂNG TUYẾT TĨNH LẶNG",
            .defaultDurationSec = 70.0f, .atmoMode = ATMO_MODE_SPIRIT_SPARKS,
            .windDirection = { -0.82f, 0.57f }, .windSpeedMps = 3.8f, .windTurbulence = 0.28f,
            .accentColor = { 175, 225, 255, 255 }, .xpMultiplier = 1.0f
        },
        {
            .type = OW_WEATHER_SPIRIT_PHENOM, .name = "Băng Linh Cuồng Phong",
            .startBanner = "HÀN THỦY LINH KHÍ! x1.5 EXP VÕ HỌC & +15% TỐC CHẠY!",
            .defaultDurationSec = 50.0f, .atmoMode = ATMO_MODE_SPIRIT_SPARKS,
            .windDirection = { -0.70f, 0.70f }, .windSpeedMps = 7.2f, .windTurbulence = 0.48f,
            .accentColor = { 135, 240, 255, 255 }, .moveSpeedBonus = 0.15f, .xpMultiplier = 1.50f,
            .spawnSpiritOrbs = true
        }
    },
    .spawnerPresetCount = 4,
    .spawnerPresets = {
        { "NHA BAY THUY YEU (36 QUAI)", "TE DAN NHA BAY THUY YEU!", OW_SPAWN_MONSTER_PACK, MONSTER_SWARM_MELEE, 36, 0, 0 },
        { "TRIEU HOI BANG YEU (80 QUAI)", "80 QUAI TRAN RA KHAP MAU SON!", OW_SPAWN_MONSTER_PACK, MONSTER_SWARM_MELEE, 80, 0, 0 },
        { "GOI BOSS HAN THUY TON GIA", "HAN THUY TON GIA THUC TINH!", OW_SPAWN_WORLD_BOSS, MONSTER_ELITE_GUARD, 1, 0, 1 },
        { "MOI CAO THU TY THI (1v1)", "CAO THU GIANG HO NHAP LOI DAI!", OW_SPAWN_AI_RIVAL_SPAR, MONSTER_SWARM_MELEE, 1, 0, 0 }
    },
    .pvpConfig = {
        .sparRingRadius = 12.0f, .sparRewardGold = 60, .sparRewardSkillXp = 60,
        .slaughterDmgBonus = 0.08f, .slaughterSpeedBonus = 0.15f, .bountyInfamyThreshold = 2
    }
};

static const OWRealmDef kLySonFireRealm = {
    .realmId         = 2,
    .realmNameVN     = "Xích Hỏa Sơn — Lý Sơn",
    .hubNameVN       = "Vọng Hỏa Đồn [An Toàn]",
    .recommendedRealm = CULT_TIEN_THIEN,
    .monsterHpScale  = 1.80f,
    .monsterDmgScale = 1.55f,
    .settlementKind  = OW_SETTLEMENT_VOLCANIC_SHRINE,
    .scaleWithMap    = true,
    .safeCenter      = { 144.0f, 0.0f, 105.0f },
    .safeRadius      = 18.0f,
    .daTauNpcPos     = { 140.5f, 0.0f, 101.0f },
    .alchemistPos    = { 147.5f, 0.0f, 102.0f },
    .stelePos        = { 138.0f, 0.0f, 109.0f },
    .altarPos        = { 172.0f, 0.0f, 128.0f },
    .duelBannerPos   = { 158.0f, 0.0f, 116.0f },
    .waystonePos     = { 145.0f, 0.0f, 114.0f },
    .defaultStartPos = { 144.0f, 0.0f, 105.0f },
    .dunesCenter     = { 172.0f, 0.0f, 128.0f },
    .canyonCenter    = { 112.0f, 0.0f, 136.0f },
    .badlandsCenter  = { 182.0f, 0.0f, 74.0f  },
    .zoneCount = 4,
    .zones = {
        { { 144.0f, 0.0f, 105.0f }, 18.0f, "Đỉnh Thới Lới [An Toàn]" },
        { { 172.0f, 0.0f, 128.0f }, 28.0f, "Triền Đá Bazan [Tân Thủ]" },
        { { 112.0f, 0.0f, 136.0f }, 36.0f, "Miệng Núi Lửa [Giang Hồ]" },
        { { 182.0f, 0.0f, 74.0f  }, 38.0f, "Huyết Diệm Dung Nham [Hung Hiểm]" }
    },
    .nodeCount = 10,
    .nodes = {
        { OW_NODE_HERB, 150.0f, 111.0f, true },
        { OW_NODE_HERB, 136.0f, 99.0f,  true },
        { OW_NODE_HERB, 166.0f, 122.0f, true },
        { OW_NODE_HERB, 118.0f, 132.0f, true },
        { OW_NODE_ORE_VEIN, 176.0f, 134.0f, true },
        { OW_NODE_ORE_VEIN, 108.0f, 142.0f, true },
        { OW_NODE_ORE_VEIN, 174.0f, 82.0f,  true },
        { OW_NODE_BURIED_CHEST, 122.0f, 140.0f, true },
        { OW_NODE_BURIED_CHEST, 168.0f, 88.0f,  true },
        { OW_NODE_GOLDEN_RELIC_CHEST, 186.0f, 70.0f, true }
    },
    .windSurgeCount = 4,
    .windSurges = {
        { 158.0f, 0.0f, 116.0f },
        { 128.0f, 0.0f, 124.0f },
        { 164.0f, 0.0f, 92.0f  },
        { 178.0f, 0.0f, 76.0f  }
    },
    .campCount = 5,
    .camps = {
        { { 172.0f, 0.0f, 128.0f }, 5, 2, MONSTER_SWARM_MELEE },
        { { 112.0f, 0.0f, 136.0f }, 4, 2, MONSTER_RANGED_CASTER },
        { { 164.0f, 0.0f, 88.0f  }, 5, 2, MONSTER_LEAPER },
        { { 182.0f, 0.0f, 74.0f  }, 2, 2, MONSTER_ELITE_GUARD },
        { { 154.0f, 0.0f, 114.0f }, 5, 2, MONSTER_AVIAN_CROW }
    },
    .hordeZoneCount = 6,
    .hordeZones = {
        { { 172.0f, 0.0f, 128.0f }, 18.0f, 2, 22, 48, 4.4f, 10, 0.16f, 0.10f, 0 },
        { { 112.0f, 0.0f, 136.0f }, 22.0f, 2, 28, 60, 3.9f, 12, 0.22f, 0.16f, 1 },
        { { 190.0f, 0.0f, 138.0f }, 20.0f, 2, 26, 56, 4.0f, 12, 0.20f, 0.18f, 1 },
        { { 164.0f, 0.0f, 88.0f  }, 22.0f, 2, 30, 64, 3.6f, 14, 0.25f, 0.15f, 1 },
        { { 182.0f, 0.0f, 74.0f  }, 24.0f, 2, 34, 72, 3.4f, 16, 0.28f, 0.18f, 2 },
        { { 102.0f, 0.0f, 92.0f  }, 20.0f, 2, 24, 52, 4.2f, 10, 0.18f, 0.14f, 1 }
    },
    .linhMachCount = 2,
    .linhMachs = {
        { { 137.0f, 0.0f, 98.0f  }, 4.6f, 2, 40, "Thới Lới Hỏa Mạch" },
        { { 116.0f, 0.0f, 134.0f }, 4.8f, 2, 41, "Miệng Núi Lửa Linh Điểm" }
    },
    .steleCount = 3,
    .martialSteles = {
        {
            .pos = { 114.0f, 0.0f, 140.0f }, .element = 2, .poiBit = 42,
            .titleVN = "Cổ Bi Thới Lới — Liệt Hỏa Cước",
            .inscriptionVN = "Dùng phản lực địa hỏa phát cước: lĩnh ngộ Phi Hỏa Xung Cước và Viêm Hồ Bán Nguyệt Cước.",
            .unlockSkillName = "LHPT_PHI_HOA_XUNG_CUOC",
            .unlockSkillName2 = "LHPT_VIEM_HO_BAN_NGUYET_CUOC",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_LIET_HOA_PHAN_THIEN_CUOC, .unlockLoreId = 10, .grantQi = 110u
        },
        {
            .pos = { 166.0f, 0.0f, 126.0f }, .element = 2, .poiBit = 43,
            .titleVN = "Bia Cổng Tò Vò — Giáng Long Kỳ Ngộ",
            .inscriptionVN = "Chưởng ấn sâu ba tấc trên vách đá bazan: Tiềm Long Vật Dụng & Kháng Long Hữu Hối, kèm khẩu quyết Ngũ Hành Quy Nguyên!",
            .unlockSkillName = "GLTBC_TIEM_LONG_VAT_DUNG",
            .unlockSkillName2 = "GLTBC_KHANG_LONG_HUU_HOI",
            .unlockTamPhapId = TP_NGU_HANH_QUY_NGUYEN, .grantSetScroll = VH_SET_GIANG_LONG_THAP_BAT_CHUONG, .unlockLoreId = -1, .grantQi = 130u
        },
        {
            .pos = { 184.0f, 0.0f, 76.0f }, .element = 2, .poiBit = 44,
            .titleVN = "Cổ Bi Dung Nham — Xích Dương Lưu Tinh",
            .inscriptionVN = "Khắc ấn thái dương rực cháy giữa dung nham: lĩnh ngộ Xích Dương Điểm Chưởng và Lưu Tinh Giáng Thế Chưởng.",
            .unlockSkillName = "XDLC_XICH_DUONG_DIEM_CHUONG",
            .unlockSkillName2 = "XDLC_LUU_TINH_GIANG_THE",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_XICH_DUONG_LUU_TINH_CHUONG, .unlockLoreId = -1, .grantQi = 130u
        }
    },
    .npcCount = 5,
    .npcs = {
        {
            .npcId = NPC_XICH_VIEM, .nameVN = "Xích Viêm Tôn Sư", .titleVN = "Xích Diệm Môn Chủ",
            .role = OW_NPC_ROLE_STORY_MENTOR, .look = OW_NPC_LOOK_FIRE_MASTER,
            .pos = { 143.0f, 0.0f, 100.5f }, .yawDeg = 20.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Hỏa lực mãnh liệt đòi hỏi thân pháp linh hoạt — chớ đứng yên chịu đòn!",
            .teachSkillName = "LHPT_PHAN_DIA_TRAM_CUOC", .teachMinRealm = CULT_TIEN_THIEN
        },
        {
            .npcId = NPC_CAI_BANG, .nameVN = "Cái Bang Du Hiệp", .titleVN = "Ẩn Sĩ Cổng Tò Vò",
            .role = OW_NPC_ROLE_MARTIAL_RIVAL, .look = OW_NPC_LOOK_BEGGAR_HERMIT,
            .pos = { 163.0f, 0.0f, 124.0f }, .yawDeg = -135.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Haha! Đạt tới Tiên Thiên Cảnh rồi tới đây, lão ăn mày này truyền ngươi Kiến Long Tại Điền!",
            .teachSkillName = "GLTBC_KIEN_LONG_TAI_DIEN", .teachMinRealm = CULT_TIEN_THIEN
        },
        {
            .npcId = NPC_DATAU, .nameVN = "Sứ Giả Dã Tẩu", .titleVN = "Giang Hồ Bách Hiểu Sinh",
            .role = OW_NPC_ROLE_DATAU, .look = OW_NPC_LOOK_DATAU_SAGE,
            .pos = { 140.5f, 0.0f, 101.0f }, .yawDeg = 40.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Lý Sơn gió nóng hầm hập, có dám nhận ủy thác Dã Tẩu không?",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_ALCHEMIST, .nameVN = "Luyện Đan Sư", .titleVN = "Vọng Hỏa Dược Phòng",
            .role = OW_NPC_ROLE_ALCHEMIST, .look = OW_NPC_LOOK_ALCHEMIST,
            .pos = { 147.5f, 0.0f, 102.0f }, .yawDeg = -30.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Hỏa khoáng nơi đây luyện Tụ Khí Đan tuyệt đỉnh!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_WAYSTONE, .nameVN = "Dịch Trạm Sứ", .titleVN = "Ngũ Hành Dịch Trạm",
            .role = OW_NPC_ROLE_WAYSTONE, .look = OW_NPC_LOOK_WAYSTONE_COURIER,
            .pos = { 145.0f, 0.0f, 113.0f }, .yawDeg = 180.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Thuyền dịch trạm luôn sẵn sàng đưa ngươi tới bốn phương Ngũ Hành!",
            .teachSkillName = NULL, .teachMinRealm = 0
        }
    },
    .weatherProfileCount = 2,
    .weatherProfiles = {
        {
            .type = OW_WEATHER_CLEAR, .name = "Nắng Gắt Hỏa Sơn",
            .startBanner = "LÝ SƠN HỎA SƠN — DUNG NHAM ÂM Ỉ",
            .defaultDurationSec = 70.0f, .atmoMode = ATMO_MODE_SPIRIT_SPARKS,
            .windDirection = { 0.85f, 0.52f }, .windSpeedMps = 4.0f, .windTurbulence = 0.30f,
            .accentColor = { 255, 148, 72, 255 }, .xpMultiplier = 1.0f
        },
        {
            .type = OW_WEATHER_SPIRIT_PHENOM, .name = "Hỏa Diệm Bão Tro",
            .startBanner = "HỎA LINH BỘC PHÁT! x1.5 EXP VÕ HỌC & +15% TỐC CHẠY!",
            .defaultDurationSec = 50.0f, .atmoMode = ATMO_MODE_SPIRIT_SPARKS,
            .windDirection = { 0.72f, 0.68f }, .windSpeedMps = 7.4f, .windTurbulence = 0.50f,
            .accentColor = { 255, 112, 48, 255 }, .moveSpeedBonus = 0.15f, .xpMultiplier = 1.50f,
            .spawnSpiritOrbs = true
        }
    },
    .spawnerPresetCount = 4,
    .spawnerPresets = {
        { "NHA BAY HOA YEU (36 QUAI)", "TE DAN NHA BAY HOA YEU!", OW_SPAWN_MONSTER_PACK, MONSTER_SWARM_MELEE, 36, 2, 0 },
        { "TRIEU HOI DUNG NHAM (80 QUAI)", "80 QUAI TRAN RA KHAP HOA SON!", OW_SPAWN_MONSTER_PACK, MONSTER_SWARM_MELEE, 80, 2, 0 },
        { "GOI BOSS XICH HOA MA TON", "XICH HOA MA TON THUC TINH!", OW_SPAWN_WORLD_BOSS, MONSTER_ELITE_GUARD, 1, 2, 1 },
        { "MOI CAO THU TY THI (1v1)", "CAO THU GIANG HO NHAP LOI DAI!", OW_SPAWN_AI_RIVAL_SPAR, MONSTER_SWARM_MELEE, 1, 2, 0 }
    },
    .pvpConfig = {
        .sparRingRadius = 12.0f, .sparRewardGold = 60, .sparRewardSkillXp = 60,
        .slaughterDmgBonus = 0.08f, .slaughterSpeedBonus = 0.15f, .bountyInfamyThreshold = 2
    }
};

static const OWRealmDef kPhuQuocMetalRealm = {
    .realmId         = 4,
    .realmNameVN     = "Kim Tuyệt Cốc — Phú Quốc",
    .hubNameVN       = "Suối Tranh Kiếm Đình [An Toàn]",
    .recommendedRealm = CULT_TONG_SU,
    .monsterHpScale  = 2.15f,
    .monsterDmgScale = 1.75f,
    .settlementKind  = OW_SETTLEMENT_SWORD_PAVILION,
    .scaleWithMap    = true,
    .safeCenter      = { 101.0f, 0.0f, 144.0f },
    .safeRadius      = 18.0f,
    .daTauNpcPos     = { 97.5f,  0.0f, 140.0f },
    .alchemistPos    = { 104.5f, 0.0f, 141.0f },
    .stelePos        = { 95.0f,  0.0f, 148.0f },
    .altarPos        = { 126.0f, 0.0f, 170.0f },
    .duelBannerPos   = { 114.0f, 0.0f, 156.0f },
    .waystonePos     = { 102.0f, 0.0f, 153.0f },
    .defaultStartPos = { 101.0f, 0.0f, 144.0f },
    .dunesCenter     = { 126.0f, 0.0f, 170.0f },
    .canyonCenter    = { 76.0f,  0.0f, 188.0f },
    .badlandsCenter  = { 132.0f, 0.0f, 92.0f  },
    .zoneCount = 4,
    .zones = {
        { { 101.0f, 0.0f, 144.0f }, 18.0f, "Suối Tranh Kim Cốc [An Toàn]" },
        { { 126.0f, 0.0f, 170.0f }, 28.0f, "Bãi Quặng Hoàng Kim [Tân Thủ]" },
        { { 76.0f,  0.0f, 188.0f }, 36.0f, "Kim Tinh Đàm [Giang Hồ]" },
        { { 132.0f, 0.0f, 92.0f  }, 38.0f, "Thạch Mạch Bạch Kim [Hung Hiểm]" }
    },
    .nodeCount = 10,
    .nodes = {
        { OW_NODE_HERB, 108.0f, 150.0f, true },
        { OW_NODE_HERB, 92.0f,  138.0f, true },
        { OW_NODE_HERB, 120.0f, 166.0f, true },
        { OW_NODE_HERB, 82.0f,  182.0f, true },
        { OW_NODE_ORE_VEIN, 130.0f, 174.0f, true },
        { OW_NODE_ORE_VEIN, 72.0f,  194.0f, true },
        { OW_NODE_ORE_VEIN, 124.0f, 100.0f, true },
        { OW_NODE_BURIED_CHEST, 84.0f,  190.0f, true },
        { OW_NODE_BURIED_CHEST, 120.0f, 106.0f, true },
        { OW_NODE_GOLDEN_RELIC_CHEST, 138.0f, 84.0f, true }
    },
    .windSurgeCount = 4,
    .windSurges = {
        { 114.0f, 0.0f, 158.0f },
        { 88.0f,  0.0f, 168.0f },
        { 118.0f, 0.0f, 114.0f },
        { 130.0f, 0.0f, 94.0f  }
    },
    .campCount = 5,
    .camps = {
        { { 126.0f, 0.0f, 170.0f }, 5, 4, MONSTER_SWARM_MELEE },
        { { 76.0f,  0.0f, 188.0f }, 4, 4, MONSTER_RANGED_CASTER },
        { { 118.0f, 0.0f, 108.0f }, 5, 4, MONSTER_LEAPER },
        { { 132.0f, 0.0f, 92.0f  }, 2, 4, MONSTER_ELITE_GUARD },
        { { 108.0f, 0.0f, 152.0f }, 5, 4, MONSTER_AVIAN_CROW }
    },
    .hordeZoneCount = 6,
    .hordeZones = {
        { { 126.0f, 0.0f, 170.0f }, 18.0f, 4, 22, 48, 4.4f, 10, 0.16f, 0.10f, 0 },
        { { 76.0f,  0.0f, 188.0f }, 22.0f, 4, 28, 60, 3.9f, 12, 0.22f, 0.16f, 1 },
        { { 146.0f, 0.0f, 198.0f }, 20.0f, 4, 26, 56, 4.0f, 12, 0.20f, 0.18f, 1 },
        { { 118.0f, 0.0f, 108.0f }, 22.0f, 4, 30, 64, 3.6f, 14, 0.25f, 0.15f, 1 },
        { { 132.0f, 0.0f, 92.0f  }, 24.0f, 4, 34, 72, 3.4f, 16, 0.28f, 0.18f, 2 },
        { { 64.0f,  0.0f, 120.0f }, 20.0f, 4, 24, 52, 4.2f, 10, 0.18f, 0.14f, 1 }
    },
    .linhMachCount = 2,
    .linhMachs = {
        { { 94.0f,  0.0f, 136.0f }, 4.6f, 4, 50, "Suối Tranh Kim Mạch" },
        { { 124.0f, 0.0f, 100.0f }, 5.0f, 5, 51, "Kiếm Đình Thái Cực Đài" }
    },
    .steleCount = 2,
    .martialSteles = {
        {
            .pos = { 76.0f, 0.0f, 184.0f }, .element = 4, .poiBit = 52,
            .titleVN = "Cổ Bi Kim Tinh — Thiên Cang Kiếm Pháp",
            .inscriptionVN = "Ba vết kiếm khắc sâu vào đá trắng: Toái Giáp Trảm, Thiên La Kiếm Võng và Chấn Âm Kiếm Trận.",
            .unlockSkillName = "TCDK_TOAI_GIAP_TRAM",
            .unlockSkillName2 = "TCDK_THIEN_LA_KIEM_VONG",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_THIEN_CANG_DOAN_KIM_KIEM, .unlockLoreId = 11, .grantQi = 140u
        },
        {
            .pos = { 120.0f, 0.0f, 106.0f }, .element = 4, .poiBit = 53,
            .titleVN = "Kiếm Bi Bạch Kim — Canh Kim Kiếm Vực",
            .inscriptionVN = "Đỉnh cao hộ thân của Kim Kiếm Môn: Kim Cang Phản Chấn và Canh Kim Kiếm Vực.",
            .unlockSkillName = "TCDK_KIM_CANG_PHAN_CHAN",
            .unlockSkillName2 = "TCDK_CANH_KIM_KIEM_VUC",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_THIEN_CANG_DOAN_KIM_KIEM, .unlockLoreId = -1, .grantQi = 150u
        }
    },
    .npcCount = 4,
    .npcs = {
        {
            .npcId = NPC_KIEM_LAO, .nameVN = "Kiếm Lão Độc Cô", .titleVN = "Kiếm Đình Ẩn Lão",
            .role = OW_NPC_ROLE_STORY_MENTOR, .look = OW_NPC_LOOK_SWORD_MASTER,
            .pos = { 100.0f, 0.0f, 139.5f }, .yawDeg = 15.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Kiếm đạo vô hình, Ngũ Hành quy nhất — Hắc Diện Tôn Giả đang chờ ngươi ở Thạch Mạch Bạch Kim.",
            .teachSkillName = "TCDK_CHAN_AM_KIEM_TRAN", .teachMinRealm = CULT_TONG_SU
        },
        {
            .npcId = NPC_DATAU, .nameVN = "Sứ Giả Dã Tẩu", .titleVN = "Giang Hồ Bách Hiểu Sinh",
            .role = OW_NPC_ROLE_DATAU, .look = OW_NPC_LOOK_DATAU_SAGE,
            .pos = { 97.5f, 0.0f, 140.0f }, .yawDeg = 35.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Ngươi đã đi gần trọn Ngũ Hành rồi đấy! Vẫn còn ủy thác thử thách cho bậc Tông Sư!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_ALCHEMIST, .nameVN = "Luyện Đan Sư", .titleVN = "Kim Cốc Dược Phòng",
            .role = OW_NPC_ROLE_ALCHEMIST, .look = OW_NPC_LOOK_ALCHEMIST,
            .pos = { 104.5f, 0.0f, 141.0f }, .yawDeg = -30.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Trước trận quyết chiến nhớ chuẩn bị đủ Hồi Sinh Đan và Tụ Khí Dịch!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_WAYSTONE, .nameVN = "Dịch Trạm Sứ", .titleVN = "Ngũ Hành Dịch Trạm",
            .role = OW_NPC_ROLE_WAYSTONE, .look = OW_NPC_LOOK_WAYSTONE_COURIER,
            .pos = { 102.0f, 0.0f, 152.0f }, .yawDeg = 180.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Muốn quay lại Bạch Khê Thôn thăm Trần Mộc Bá bất cứ lúc nào cũng được!",
            .teachSkillName = NULL, .teachMinRealm = 0
        }
    },
    .weatherProfileCount = 2,
    .weatherProfiles = {
        {
            .type = OW_WEATHER_CLEAR, .name = "Gió Biển Kim Cốc",
            .startBanner = "PHÚ QUỐC KIM CỐC — SUỐI VÀNG LẤP LÁNH",
            .defaultDurationSec = 70.0f, .atmoMode = ATMO_MODE_SPIRIT_SPARKS,
            .windDirection = { 0.86f, -0.50f }, .windSpeedMps = 3.6f, .windTurbulence = 0.26f,
            .accentColor = { 255, 228, 138, 255 }, .xpMultiplier = 1.0f
        },
        {
            .type = OW_WEATHER_SPIRIT_PHENOM, .name = "Kim Khí Quang Vũ",
            .startBanner = "KIM LINH TỤ MẠCH! x1.5 EXP VÕ HỌC & +15% TỐC CHẠY!",
            .defaultDurationSec = 50.0f, .atmoMode = ATMO_MODE_SPIRIT_SPARKS,
            .windDirection = { 0.78f, -0.62f }, .windSpeedMps = 6.8f, .windTurbulence = 0.44f,
            .accentColor = { 255, 240, 175, 255 }, .moveSpeedBonus = 0.15f, .xpMultiplier = 1.50f,
            .spawnSpiritOrbs = true
        }
    },
    .spawnerPresetCount = 4,
    .spawnerPresets = {
        { "NHA BAY KIM YEU (36 QUAI)", "TE DAN NHA BAY KIM YEU!", OW_SPAWN_MONSTER_PACK, MONSTER_SWARM_MELEE, 36, 4, 0 },
        { "TRIEU HOI QUANG YEU (80 QUAI)", "80 QUAI TRAN RA KHAP KIM COC!", OW_SPAWN_MONSTER_PACK, MONSTER_SWARM_MELEE, 80, 4, 0 },
        { "GOI BOSS BACH KIM TON GIA", "BACH KIM TON GIA THUC TINH!", OW_SPAWN_WORLD_BOSS, MONSTER_ELITE_GUARD, 1, 4, 1 },
        { "MOI CAO THU TY THI (1v1)", "CAO THU GIANG HO NHAP LOI DAI!", OW_SPAWN_AI_RIVAL_SPAR, MONSTER_SWARM_MELEE, 1, 4, 0 }
    },
    .pvpConfig = {
        .sparRingRadius = 12.0f, .sparRewardGold = 60, .sparRewardSkillXp = 60,
        .slaughterDmgBonus = 0.08f, .slaughterSpeedBonus = 0.15f, .bountyInfamyThreshold = 2
    }
};

const OWRealmDef *OWRealm_GetMauSonWater(void) { return &kMauSonWaterRealm; }
const OWRealmDef *OWRealm_GetLySonFire(void)   { return &kLySonFireRealm; }
const OWRealmDef *OWRealm_GetPhuQuocMetal(void) { return &kPhuQuocMetalRealm; }

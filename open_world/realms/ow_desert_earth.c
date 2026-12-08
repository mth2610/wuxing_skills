// open_world/realms/ow_desert_earth.c
// Data-driven configuration for Realm 3: Hoàng Thổ Đại Mạc (NINH_THUAN — Earth Element).
// Zero engine logic here: tune weather, spawner presets, zones, and PvP rules purely via data.
#include "open_world/realms/ow_desert_earth.h"
#include "open_world/ow_cultivation.h"
#include "open_world/ow_story.h"
#include "skills/vo_hoc/vo_hoc_codex.h"

static const OWRealmDef kDesertEarthRealm = {
    .realmId         = 3,
    .realmNameVN     = "Hoàng Thổ Đại Mạc — Ninh Thuận",
    .hubNameVN       = "Ốc Đảo Hoàng Sa [An Toàn]",
    .recommendedRealm = CULT_HAU_THIEN,
    .monsterHpScale  = 1.25f,
    .monsterDmgScale = 1.15f,
    .settlementKind  = OW_SETTLEMENT_OASIS_CARAVAN,
    .scaleWithMap    = true,
    .safeCenter      = { 170.68f, 0.0f, 230.41f },
    .safeRadius      = 22.0f,
    .daTauNpcPos     = { 163.5f,  0.0f, 224.0f  },
    .alchemistPos    = { 168.0f,  0.0f, 226.5f  },
    .stelePos        = { 157.5f,  0.0f, 219.0f  },
    .altarPos        = { 132.0f,  0.0f, 192.0f  }, // Tế Đàn Vạn Yêu tại Đồi Cát Phong Sa
    .duelBannerPos   = { 147.0f,  0.0f, 212.0f  }, // Cờ Tỉ Thí ngay rìa Ốc Đảo An Toàn
    .waystonePos     = { 161.0f,  0.0f, 234.0f  },
    .defaultStartPos = { 160.0f,  0.0f, 222.0f  },
    .dunesCenter     = { 135.0f,  0.0f, 195.0f  },
    .canyonCenter    = { 94.10f,  0.0f, 150.0f  },
    .badlandsCenter  = { 65.0f,   0.0f, 95.0f   },
    .zoneCount = 4,
    .zones = {
        { { 170.68f, 0.0f, 230.41f }, 22.0f, "Ốc Đảo Hoàng Sa [An Toàn]" },
        { { 135.0f,  0.0f, 195.0f  }, 32.0f, "Đồi Cát Phong Sa [Tân Thủ]" },
        { { 94.10f,  0.0f, 150.0f  }, 45.0f, "Thạch Lâm Cổ Đạo [Giang Hồ]" },
        { { 65.0f,   0.0f, 95.0f   }, 40.0f, "Huyết Đạo Hắc Diện [Hung Hiểm]" }
    },
    .nodeCount = 16,
    .nodes = {
        // 6 Oasis Herbs around safe shore
        { OW_NODE_HERB, 184.0f, 236.0f, true },
        { OW_NODE_HERB, 176.0f, 244.0f, true },
        { OW_NODE_HERB, 160.0f, 241.0f, true },
        { OW_NODE_HERB, 156.0f, 225.0f, true },
        { OW_NODE_HERB, 165.0f, 217.0f, true },
        { OW_NODE_HERB, 179.0f, 219.0f, true },
        // 6 Earth Ore Veins
        { OW_NODE_ORE_VEIN, 144.0f, 206.0f, true },
        { OW_NODE_ORE_VEIN, 128.0f, 188.0f, true },
        { OW_NODE_ORE_VEIN, 108.0f, 166.0f, true },
        { OW_NODE_ORE_VEIN, 94.0f,  144.0f, true },
        { OW_NODE_ORE_VEIN, 82.0f,  158.0f, true },
        { OW_NODE_ORE_VEIN, 78.0f,  126.0f, true },
        // 4 Buried & Golden Relic Chests
        { OW_NODE_BURIED_CHEST,       122.0f, 178.0f, true },
        { OW_NODE_BURIED_CHEST,       98.0f,  132.0f, true },
        { OW_NODE_GOLDEN_RELIC_CHEST, 72.0f,  104.0f, true },
        { OW_NODE_GOLDEN_RELIC_CHEST, 58.0f,  88.0f,  false }
    },
    .windSurgeCount = 4,
    .windSurges = {
        { 149.0f, 0.0f, 210.0f },
        { 116.0f, 0.0f, 174.0f },
        { 105.0f, 0.0f, 138.0f },
        { 80.0f,  0.0f, 128.0f }
    },
    .campCount = 7,
    .camps = {
        { { 136.0f, 0.0f, 196.0f }, 6, 3, MONSTER_SWARM_MELEE },
        { { 126.0f, 0.0f, 184.0f }, 5, 3, MONSTER_SWARM_MELEE },
        { { 96.0f,  0.0f, 152.0f }, 4, 3, MONSTER_RANGED_CASTER },
        { { 84.0f,  0.0f, 138.0f }, 5, 3, MONSTER_LEAPER },
        { { 66.0f,  0.0f, 96.0f  }, 2, 3, MONSTER_ELITE_GUARD },
        { { 150.0f, 0.0f, 212.0f }, 5, 3, MONSTER_AVIAN_CROW },
        { { 136.0f, 0.0f, 196.0f }, 5, 3, MONSTER_AVIAN_CROW }
    },
    .hordeZoneCount = 7,
    .hordeZones = {
        // Starter Dunes: approachable swarmer packs
        { { 136.0f, 0.0f, 196.0f }, 18.0f, 3, 22, 46, 4.5f, 10, 0.15f, 0.10f, 0 },
        { { 120.0f, 0.0f, 178.0f }, 20.0f, 3, 26, 54, 4.2f, 12, 0.20f, 0.12f, 1 },
        // Relic Canyon: fast leapers + elemental spitters
        { { 96.0f,  0.0f, 152.0f }, 22.0f, 3, 30, 62, 3.8f, 14, 0.25f, 0.18f, 1 },
        { { 84.0f,  0.0f, 134.0f }, 20.0f, 3, 28, 58, 4.0f, 12, 0.22f, 0.16f, 1 },
        // Blood Badlands: dense Vampire-Survivors chaos + Alpha Brutes
        { { 65.0f,  0.0f, 95.0f  }, 24.0f, 3, 36, 75, 3.3f, 16, 0.28f, 0.18f, 2 },
        { { 112.0f, 0.0f, 118.0f }, 22.0f, 3, 28, 60, 4.0f, 12, 0.22f, 0.15f, 1 },
        { { 142.0f, 0.0f, 148.0f }, 20.0f, 3, 24, 52, 4.4f, 10, 0.18f, 0.12f, 1 }
    },
    .linhMachCount = 2,
    .linhMachs = {
        { { 176.0f, 0.0f, 236.0f }, 4.6f, 3, 20, "Ốc Đảo Hoàng Thổ Linh Mạch" },
        { { 98.0f,  0.0f, 146.0f }, 4.8f, 3, 21, "Thạch Lâm Địa Mạch" }
    },
    .steleCount = 2,
    .martialSteles = {
        {
            .pos = { 92.0f, 0.0f, 148.0f }, .element = 3, .poiBit = 22,
            .titleVN = "Cổ Bi Thạch Lâm — Bàn Thạch Bát Cực",
            .inscriptionVN = "Khắc sâu vào đá đỏ: 'Thiết Sơn Khảo mượn thân làm núi, Thạch Trụ Xung Thiên dẫn địa chấn hất tung địch thủ'.",
            .unlockSkillName = "BTBC_THIET_SON_KHAO",
            .unlockSkillName2 = "BTBC_THACH_TRU_XUNG_THIEN",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_BAN_THACH_BAT_CUC_QUYEN, .unlockLoreId = 6, .grantQi = 80u
        },
        {
            .pos = { 68.0f, 0.0f, 100.0f }, .element = 3, .poiBit = 23,
            .titleVN = "Bia Cổ Huyết Đạo — Băng Sơn Toái Chưởng",
            .inscriptionVN = "Tuyệt kỹ tối thượng của Bát Cực Quyền: dồn ba tầng Chấn Ấn phá tan hộ giáp, dựng Hậu Thổ Trấn Nhạc Trận.",
            .unlockSkillName = "BTBC_BANG_SON_TOAI_CHUONG",
            .unlockSkillName2 = "BTBC_HAU_THO_TRAN_NHAC_TRAN",
            .unlockTamPhapId = -1, .grantSetScroll = VH_SET_BAN_THACH_BAT_CUC_QUYEN, .unlockLoreId = 7, .grantQi = 95u
        }
    },
    .npcCount = 4,
    .npcs = {
        {
            .npcId = NPC_THACH_LAO_HAN, .nameVN = "Thạch Lão Hán", .titleVN = "Bàn Thạch Thủ Vệ",
            .role = OW_NPC_ROLE_STORY_MENTOR, .look = OW_NPC_LOOK_EARTH_MASTER,
            .pos = { 166.5f, 0.0f, 229.0f }, .yawDeg = -135.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Bão cát Ninh Thuận khắc nghiệt lắm — giữ vững tấn pháp Bàn Thạch rồi hẵng tiến sâu vào Thạch Lâm!",
            .teachSkillName = "BTBC_KHAI_SON_THACH_DAN", .teachMinRealm = CULT_LUYEN_KHI
        },
        {
            .npcId = NPC_DATAU, .nameVN = "Sứ Giả Dã Tẩu", .titleVN = "Giang Hồ Bách Hiểu Sinh",
            .role = OW_NPC_ROLE_DATAU, .look = OW_NPC_LOOK_DATAU_SAGE,
            .pos = { 163.5f, 0.0f, 224.0f }, .yawDeg = 35.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Sa mạc Hoàng Thổ lắm kho báu bị cát vùi — nhận ủy thác Dã Tẩu để truy tìm đi!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_ALCHEMIST, .nameVN = "Luyện Đan Sư", .titleVN = "Ốc Đảo Dược Phòng",
            .role = OW_NPC_ROLE_ALCHEMIST, .look = OW_NPC_LOOK_ALCHEMIST,
            .pos = { 168.0f, 0.0f, 226.5f }, .yawDeg = -45.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Hoàng Thổ Khoáng ở đây luyện được Hoàng Thổ Hộ Thể Đan rất lợi hại!",
            .teachSkillName = NULL, .teachMinRealm = 0
        },
        {
            .npcId = NPC_WAYSTONE, .nameVN = "Dịch Trạm Sứ", .titleVN = "Ngũ Hành Dịch Trạm",
            .role = OW_NPC_ROLE_WAYSTONE, .look = OW_NPC_LOOK_WAYSTONE_COURIER,
            .pos = { 161.5f, 0.0f, 233.0f }, .yawDeg = 140.0f, .requireStoryFlag = -1,
            .ambientLineVN = "Lạc đà dịch trạm sẵn sàng đưa ngươi tới Mẫu Sơn, Lý Sơn hay về lại Sông Quao!",
            .teachSkillName = NULL, .teachMinRealm = 0
        }
    },
    .weatherProfileCount = 4,
    .weatherProfiles = {
        {
            .type                = OW_WEATHER_CLEAR,
            .name                = "Nắng Vàng Gió Nhẹ",
            .startBanner         = "BẦU TRỜI HOÀNG SA QUANG ĐÃNG — THÍCH HỢP DẠO CẢNH & KHAI KHOÁNG",
            .defaultDurationSec  = 65.0f,
            .atmoMode            = ATMO_MODE_DESERT_DUST,
            .windDirection       = { 0.85f, 0.52f },
            .windSpeedMps        = 3.4f,
            .windTurbulence      = 0.25f,
            .accentColor         = { 245, 218, 135, 255 },
            .moveSpeedBonus      = 0.0f,
            .xpMultiplier        = 1.0f,
            .revealHiddenNodes   = false,
            .spawnSpiritOrbs     = false,
            .spawnMeteorNodes    = false,
            .vortexSpawnInterval = 0.0f
        },
        {
            .type                = OW_WEATHER_STORM,
            .name                = "Bão Cát Hoàng Sa",
            .startBanner         = "CUỒNG PHONG BÃO CÁT! +25% TỐC CHẠY & LỘ DIỆN RƯƠNG CỔ MỘ!",
            .defaultDurationSec  = 50.0f,
            .atmoMode            = ATMO_MODE_DESERT_DUST,
            .windDirection       = { 0.92f, 0.38f },
            .windSpeedMps        = 11.5f,
            .windTurbulence      = 0.85f,
            .accentColor         = { 245, 175, 85, 255 },
            .moveSpeedBonus      = 0.25f,
            .xpMultiplier        = 1.25f,
            .revealHiddenNodes   = true,
            .spawnSpiritOrbs     = false,
            .spawnMeteorNodes    = false,
            .vortexSpawnInterval = 9.0f
        },
        {
            .type                = OW_WEATHER_SPIRIT_PHENOM,
            .name                = "Hải Thị Thận Lâu",
            .startBanner         = "ẢO ẢNH HẢI THỊ THẬN LÂU! LINH CHÂU XUẤT HIỆN & x1.5 EXP VÕ HỌC!",
            .defaultDurationSec  = 50.0f,
            .atmoMode            = ATMO_MODE_SPIRIT_SPARKS,
            .windDirection       = { -0.60f, 0.80f },
            .windSpeedMps        = 4.5f,
            .windTurbulence      = 0.45f,
            .accentColor         = { 115, 240, 235, 255 },
            .moveSpeedBonus      = 0.10f,
            .xpMultiplier        = 1.50f,
            .revealHiddenNodes   = false,
            .spawnSpiritOrbs     = true,
            .spawnMeteorNodes    = false,
            .vortexSpawnInterval = 0.0f
        },
        {
            .type                = OW_WEATHER_CATACLYSM,
            .name                = "Mưa Thiên Thạch",
            .startBanner         = "THIÊN THẠCH GIÁNG THẾ! KHOÁNG THẠCH HUYỀN THOẠI RƠI KHẮP SA MẠC!",
            .defaultDurationSec  = 45.0f,
            .atmoMode            = ATMO_MODE_WAR_EMBERS,
            .windDirection       = { 0.45f, -0.89f },
            .windSpeedMps        = 7.8f,
            .windTurbulence      = 0.70f,
            .accentColor         = { 255, 125, 70, 255 },
            .moveSpeedBonus      = 0.10f,
            .xpMultiplier        = 1.35f,
            .revealHiddenNodes   = false,
            .spawnSpiritOrbs     = false,
            .spawnMeteorNodes    = true,
            .vortexSpawnInterval = 0.0f
        }
    },
    .spawnerPresetCount = 6,
    .spawnerPresets = {
        {
            .label       = "NHA BAY SA YEU (36 QUAI)",
            .bannerText  = "TE DAN VAN YEU NHA BAY SA YEU! SONG QUAI TRAN TOI!",
            .actionKind  = OW_SPAWN_MONSTER_PACK,
            .monsterKind = MONSTER_SWARM_MELEE,
            .count       = 36,
            .element     = 3,
            .bossVariant = 0
        },
        {
            .label       = "TRIEU HOI SONG YEU (80 QUAI)",
            .bannerText  = "DAI TRAN CUONG YEU! 80 QUAI TRAN RA KHAP SA MAC!",
            .actionKind  = OW_SPAWN_MONSTER_PACK,
            .monsterKind = MONSTER_SWARM_MELEE,
            .count       = 80,
            .element     = 3,
            .bossVariant = 0
        },
        {
            .label       = "GOI BOSS HAC DIEN TON GIA",
            .bannerText  = "HAC DIEN TON GIA GIANG LAM SA MAC!",
            .actionKind  = OW_SPAWN_WORLD_BOSS,
            .monsterKind = MONSTER_ELITE_GUARD,
            .count       = 1,
            .element     = 3,
            .bossVariant = 0
        },
        {
            .label       = "GOI BOSS MOC LINH CO THU",
            .bannerText  = "MOC LINH CO THU THUC TINH GIUA SA MAC!",
            .actionKind  = OW_SPAWN_WORLD_BOSS,
            .monsterKind = MONSTER_ELITE_GUARD,
            .count       = 1,
            .element     = 1,
            .bossVariant = 1
        },
        {
            .label       = "MOI CAO THU TY THI (1v1)",
            .bannerText  = "CAO THU GIANG HO NHAP LOI DAI TY THI! (DUNG O 1 HP)",
            .actionKind  = OW_SPAWN_AI_RIVAL_SPAR,
            .monsterKind = MONSTER_SWARM_MELEE,
            .count       = 1,
            .element     = 3,
            .bossVariant = 0
        },
        {
            .label       = "GOI AC NHAN DO SAT (PK)",
            .bannerText  = "AC NHAN HUYET SAT XUAT HIEN! CHIEN DAU SINH TU!",
            .actionKind  = OW_SPAWN_AI_RIVAL_PK,
            .monsterKind = MONSTER_SWARM_MELEE,
            .count       = 1,
            .element     = 2,
            .bossVariant = 0
        }
    },
    .pvpConfig = {
        .sparRingRadius        = 12.0f,
        .sparRewardGold        = 60,
        .sparRewardSkillXp     = 60,
        .slaughterDmgBonus     = 0.08f,
        .slaughterSpeedBonus   = 0.15f,
        .bountyInfamyThreshold = 2
    }
};

const OWRealmDef *OWRealm_GetDesertEarth(void) {
    return &kDesertEarthRealm;
}

// open_world/ow_story_data.c
// Pure Data Table for the 5-Act Jianghu Mystery: "Ngũ Hành Mật Ấn — Giang Hồ Khởi Phong Vân"
// Prologue + Act I (Sông Quao — Bạch Khê Thôn, 8 handcrafted quests)
// Acts II-V (Ninh Thuận, Mẫu Sơn, Lý Sơn, Phú Quốc, 16 quests)
// 12 Lore Codex entries + organic Võ Học acquisition hints for all 8 sets.
#include "open_world/ow_story.h"
#include "open_world/ow_cultivation.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include <string.h>

static const StoryQuestDef kStoryQuests[] = {
    // =========================================================================
    // ACT I — THÔN NHỎ PHONG BA (SÔNG QUAO · MỘC · BẠCH KHÊ THÔN)
    // =========================================================================
    {
        .questId = 0, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Sương Sớm Bạch Khê",
        .objectiveTextVN = "Gặp Trần Mộc Bá tại sân đình Bạch Khê Thôn [F]",
        .summaryVN = "Sương mai phủ kín Bạch Khê Thôn. Trần Mộc Bá — lão tiều phu đã nuôi nấng ngươi từ nhỏ — đang đợi ở sân đình.",
        .objType = STORY_OBJ_TALK_NPC,
        .targetNpcId = NPC_TRAN_MOC_BA,
        .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 25, .rewardQi = 20u,
        .rewardTamPhapId = -1, .rewardLoreId = 0, .rewardStoryFlag = SFLAG_PROLOGUE_INTRO_DONE,
        .dialogueCount = 3,
        .dialogue = {
            {
                .speakerName = "Trần Mộc Bá", .speakerTitle = "Lão Tiều Phu Bạch Khê",
                .text = "Dậy rồi sao? Sáng nay gió từ thượng nguồn Sông Quao mang theo hàn khí rất lạ. Lũ dã thú quanh đồi cỏ cũng trở nên hung hãn bất thường...",
                .choiceCount = 0, .setStoryFlag = -1
            },
            {
                .speakerName = "Trần Mộc Bá", .speakerTitle = "Lão Tiều Phu Bạch Khê",
                .text = "Ngươi tay không tấc sắt, bước ra khỏi cổng làng rất dễ gặp họa. Trước khi đi hái thuốc giúp A Thanh, hãy ra Mộc Nhân Cọc thử lại quyền cước cơ bản và thế gạt đòn!",
                .choiceCount = 2,
                .choiceLabels = { "Con sẽ luyện tập ngay!", "Vết sẹo trên tay ông lại đau sao?" },
                .choiceNextLine = { 2, 2 },
                .setStoryFlag = -1
            },
            {
                .speakerName = "Trần Mộc Bá", .speakerTitle = "Lão Tiều Phu Bạch Khê",
                .text = "Bệnh cũ ba mươi năm trước thôi, không đáng ngại... Đi đi! Đánh trúng Bia Đá / Mộc Nhân ở rìa sân 3 quyền cho thông gân cốt rồi quay lại gặp A Thanh.",
                .choiceCount = 0, .setStoryFlag = SFLAG_PROLOGUE_INTRO_DONE
            }
        }
    },
    {
        .questId = 1, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Quyền Cước Nhập Môn",
        .objectiveTextVN = "Luyện quyền tay không đánh trúng Bia Luyện Công 3 lần",
        .summaryVN = "Chưa có nội lực hay bí kíp, ngươi chỉ có thể dựa vào quyền cước cơ bản (Chuột Trái) và thế đỡ đòn để tôi luyện thân thủ.",
        .objType = STORY_OBJ_HIT_DUMMY,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 3,
        .targetPosBase = { 88.5f, 0.0f, 154.0f },
        .rewardGold = 30, .rewardQi = 25u,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 2, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Dược Thảo Bờ Suối",
        .objectiveTextVN = "Nói chuyện với A Thanh tại Dược Phòng Bạch Khê [F]",
        .summaryVN = "Vết thương cũ của Trần Mộc Bá tái phát nặng hơn. A Thanh đang cần thảo dược tươi bên bờ suối để sắc thuốc trấn hàn.",
        .objType = STORY_OBJ_TALK_NPC,
        .targetNpcId = NPC_A_THANH,
        .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 25, .rewardQi = 20u,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 2,
        .dialogue = {
            {
                .speakerName = "A Thanh", .speakerTitle = "Y Nữ Bạch Khê Thôn",
                .text = "May quá ngươi tới rồi! Cơn hàn độc trong người Mộc Bá đêm qua lại phát tác — mạch đập lạnh như băng, chẳng giống phong hàn thông thường chút nào.",
                .choiceCount = 0, .setStoryFlag = -1
            },
            {
                .speakerName = "A Thanh", .speakerTitle = "Y Nữ Bạch Khê Thôn",
                .text = "Ngươi ra ven bãi cỏ quanh làng hái giúp ta 2 gốc Thanh Khê Linh Thảo [F]. Nhớ cẩn thận mấy con yêu thú nhỏ ngoài rìa cổng làng nhé!",
                .choiceCount = 0, .setStoryFlag = -1
            }
        }
    },
    {
        .questId = 3, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Hái Thảo Ven Suối",
        .objectiveTextVN = "Thu thập 2 Linh Thảo / Khoáng quanh Bạch Khê Thôn [F]",
        .summaryVN = "Theo luồng gió dẫn lối [C] tìm 2 gốc Linh Thảo quanh rìa Bạch Khê Thôn mang về cho A Thanh.",
        .objType = STORY_OBJ_COLLECT_NODE,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 2,
        .targetPosBase = { 102.0f, 0.0f, 156.0f },
        .rewardGold = 45, .rewardQi = 30u,
        .rewardTamPhapId = TP_THANH_TAM_DAN_KHI,
        .rewardLoreId = 1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 4, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Tụ Khí Dưới Gốc Đào",
        .objectiveTextVN = "Tọa thiền tại Bạch Khê Linh Mạch [F] và Đột Phá Luyện Khí Cảnh",
        .summaryVN = "Ngươi đã lĩnh ngộ [Thanh Tâm Dẫn Khí Quyết]. Hãy tới Linh Mạch dưới gốc hoa đào Bạch Khê, tọa thiền tụ đủ 100 Chân Khí rồi vượt qua Kiếp Tâm Ma để bước vào Luyện Khí Cảnh!",
        .objType = STORY_OBJ_BREAKTHROUGH,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = CULT_LUYEN_KHI,
        .targetPosBase = { 82.0f, 0.0f, 144.0f },
        .rewardGold = 60, .rewardQi = 35u,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 5, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Bóng Đen Đêm Thôn",
        .objectiveTextVN = "Đánh lui toán Sát Thủ Hắc Diện phục kích ngoài cổng làng!",
        .summaryVN = "Khói đen nổi lên ngoài cổng Bạch Khê! Bọn áo đen đeo mặt nạ truy tìm 'Mộc Mạch Ngọc Ấn' đã mò tới thôn nhỏ.",
        .objType = STORY_OBJ_DEFEAT_ENCOUNTER,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 3,
        .targetPosBase = { 114.0f, 0.0f, 168.0f },
        .spawnCount = 3, .spawnElement = 1, .spawnKind = MONSTER_SWARM_MELEE,
        .rewardGold = 90, .rewardQi = 55u,
        .rewardTamPhapId = -1, .rewardLoreId = 2, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 6, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Bí Mật Mộc Mạch Ngọc Ấn",
        .objectiveTextVN = "Quay lại gặp Trần Mộc Bá nghe chân tướng ba mươi năm trước [F]",
        .summaryVN = "Trong lúc đẩy lùi bọn Hắc Diện, Trần Mộc Bá đã thi triển một chưởng kinh thiên trước khi quỵ xuống vì độc phát.",
        .objType = STORY_OBJ_TALK_NPC,
        .targetNpcId = NPC_TRAN_MOC_BA,
        .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 100, .rewardQi = 50u,
        .rewardSkill1 = "TTC_BE_CAN_CHUONG",
        .rewardSkill2 = "TTC_DUONG_CAN_HOI_TUC",
        .rewardTamPhapId = -1, .rewardLoreId = 3,
        .rewardStoryFlag = SFLAG_FAST_TRAVEL_OPEN,
        .dialogueCount = 4,
        .dialogue = {
            {
                .speakerName = "Trần Mộc Bá", .speakerTitle = "Cựu Hộ Pháp Ngũ Hành Minh",
                .text = "Khụ... cuối cùng chúng cũng tìm ra nơi này. Ngươi đã thấy chưởng lực vừa rồi — ta không phải tiều phu thường, mà là kẻ sống sót duy nhất của Thanh Mộc Đường sau đêm Thất Tịch Huyết Nguyệt.",
                .choiceCount = 0, .setStoryFlag = SFLAG_DATAU_UNLOCKED
            },
            {
                .speakerName = "Trần Mộc Bá", .speakerTitle = "Cựu Hộ Pháp Ngũ Hành Minh",
                .text = "Ba mươi năm trước, một kẻ nội gián đã bán đứng Ngũ Hành Minh. Giáo chủ Hắc Diện Giáo đang lần lượt phá hủy 5 Long Mạch để giải phong cấm thuật 'Thái Cực Nghịch Chuyển'!",
                .choiceCount = 2,
                .choiceLabels = { "Con sẽ thay ông giữ lấy Thanh Mộc Mạch!", "Kẻ nội gián năm xưa là ai?" },
                .choiceNextLine = { 2, 2 },
                .setStoryFlag = -1
            },
            {
                .speakerName = "Trần Mộc Bá", .speakerTitle = "Cựu Hộ Pháp Ngũ Hành Minh",
                .text = "Độc Ngũ Độc trong người ta khiến ta không thể ra khỏi thôn nữa. Hôm nay ta truyền cho ngươi hai chiêu khởi thủ của [Tồi Tâm Chưởng]: Bế Căn Chưởng và Dưỡng Căn Hồi Túc!",
                .choiceCount = 0, .setStoryFlag = -1
            },
            {
                .speakerName = "Trần Mộc Bá", .speakerTitle = "Cựu Hộ Pháp Ngũ Hành Minh",
                .text = "Hãy đi tìm Cổ Bi trong Rừng Trúc Sông Quao để lĩnh hội thêm bí kíp, rồi lên Thượng Nguồn thanh tẩy Mộc Linh đang bị tà khí khống chế. Dịch Trạm ngoài làng và Sứ Giả Dã Tẩu cũng đã sẵn sàng giúp ngươi ngao du Ngũ Hành!",
                .choiceCount = 0, .setStoryFlag = SFLAG_FAST_TRAVEL_OPEN
            }
        }
    },
    {
        .questId = 7, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Cổ Bi Giữa Rừng Trúc",
        .objectiveTextVN = "Tìm và Ngộ Đạo tại Cổ Bi Rừng Trúc Sông Quao [F]",
        .summaryVN = "Theo lời Trần Mộc Bá, tiền nhân Thanh Mộc Đường đã khắc tâm đắc Tồi Tâm Chưởng lên một Cổ Bi ẩn giữa vùng đồi cỏ và rừng trúc.",
        .objType = STORY_OBJ_INSPECT_STELE,
        .targetNpcId = 0, .targetPoiBit = 10, .targetCount = 1,
        .targetPosBase = { 126.0f, 0.0f, 182.0f },
        .rewardGold = 120, .rewardQi = 80u,
        .rewardTamPhapId = TP_MOC_SINH_HOI_XUAN, .rewardLoreId = 4, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 8, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Đột Phá Hậu Thiên",
        .objectiveTextVN = "Tụ đủ Chân Khí và đánh bại Tâm Ma để đạt Hậu Thiên Cảnh",
        .summaryVN = "Mộc Linh Thượng Nguồn đang cuồng bạo. Cần đạt tới Hậu Thiên Cảnh (mở 6 ô chiêu) mới đủ nội lực trực diện giao phong.",
        .objType = STORY_OBJ_BREAKTHROUGH,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = CULT_HAU_THIEN,
        .targetPosBase = { 148.0f, 0.0f, 212.0f },
        .rewardGold = 140, .rewardQi = 60u,
        .rewardSkill1 = "TTC_DOAN_MACH_CHUONG",
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 9, .actNumber = 1, .realmId = 1,
        .actTitleVN = "CHƯƠNG I · THÔN NHỎ PHONG BA",
        .titleVN = "Thanh Mộc Hộ Pháp",
        .objectiveTextVN = "Tiến vào Thung Lũng Thượng Nguồn hạ gục Mộc Linh Đại Tinh bị tà hóa",
        .summaryVN = "Thanh Mộc Long Mạch đang rung chuyển dữ dội. Hạ gục Mộc Linh Đại Tinh để giải trừ tà ấn và tìm manh mối về đại bản doanh Hắc Diện Giáo.",
        .objType = STORY_OBJ_DEFEAT_BOSS,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 1,
        .targetPosBase = { 110.0f, 0.0f, 92.0f },
        .bossVariant = 1, // BOSS_MOC_LINH
        .rewardGold = 320, .rewardQi = 140u,
        .rewardSkill1 = "TTC_THON_MACH_CHUONG",
        .rewardScrollSet = VH_SET_TOI_TAM_CHUONG,
        .rewardTamPhapId = -1, .rewardLoreId = 5, .rewardStoryFlag = SFLAG_ACT1_COMPLETED,
        .dialogueCount = 0
    },

    // =========================================================================
    // ACT II — HOÀNG SA CỔ ĐẠO (NINH THUẬN · THỔ · ỐC ĐẢO HOÀNG SA)
    // =========================================================================
    {
        .questId = 10, .actNumber = 2, .realmId = 3,
        .actTitleVN = "CHƯƠNG II · HOÀNG SA CỔ ĐẠO",
        .titleVN = "Lên Đường Tới Đại Mạc",
        .objectiveTextVN = "Dùng Dịch Trạm [F] hoặc Bản Đồ [TAB] khởi hành tới Hoàng Thổ Đại Mạc (Ninh Thuận)",
        .summaryVN = "Mảnh lệnh bài rơi ra từ Mộc Linh mang khắc ấn cát vàng của Hoàng Thổ Đại Mạc. Đã đến lúc rời khỏi thôn nhỏ bước chân vào giang hồ rộng lớn.",
        .objType = STORY_OBJ_TRAVEL_REALM,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 100, .rewardQi = 60u,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 11, .actNumber = 2, .realmId = 3,
        .actTitleVN = "CHƯƠNG II · HOÀNG SA CỔ ĐẠO",
        .titleVN = "Hộ Vệ Ốc Đảo Hoàng Sa",
        .objectiveTextVN = "Gặp Thạch Lão Hán tại Ốc Đảo Hoàng Sa [F]",
        .summaryVN = "Giữa biển cát Ninh Thuận, Ốc Đảo Hoàng Sa là điểm dừng chân duy nhất. Thạch Lão Hán — truyền nhân Bàn Thạch Quyền — đang canh giữ cổ đạo.",
        .objType = STORY_OBJ_TALK_NPC,
        .targetNpcId = NPC_THACH_LAO_HAN,
        .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 120, .rewardQi = 80u,
        .rewardSkill1 = "BTBC_KHAI_SON_THACH_DAN",
        .rewardSkill2 = "BTBC_BAN_THACH_KIM_CANG_GIAP",
        .rewardTamPhapId = TP_HAU_THO_BAT_DONG,
        .rewardLoreId = 6, .rewardStoryFlag = -1,
        .dialogueCount = 3,
        .dialogue = {
            {
                .speakerName = "Thạch Lão Hán", .speakerTitle = "Bàn Thạch Thủ Vệ",
                .text = "Ngươi mang ngọc bội của lão Trần Thanh Mộc Đường? Hừ, ba mươi năm rồi ta mới thấy hậu bối của Ngũ Hành Minh còn giữ được đạo tâm!",
                .choiceCount = 0, .setStoryFlag = -1
            },
            {
                .speakerName = "Thạch Lão Hán", .speakerTitle = "Bàn Thạch Thủ Vệ",
                .text = "Bọn Hắc Diện đang đào bới Cổ Mộ Thạch Lâm để cướp Hoàng Thổ Ấn. Muốn trụ vững giữa bão cát, kình lực phải trầm nặng như núi — nhận lấy hai thức đầu của [Bàn Thạch Bát Cực Quyền] và [Hậu Thổ Bất Động Tâm Kinh]!",
                .choiceCount = 0, .setStoryFlag = -1
            },
            {
                .speakerName = "Thạch Lão Hán", .speakerTitle = "Bàn Thạch Thủ Vệ",
                .text = "Tiến vào Thạch Lâm Cổ Đạo, quét sạch toán đạo tặc Hắc Diện đang khai quật hầm mộ rồi đọc Cổ Bi Hoàng Thổ!",
                .choiceCount = 0, .setStoryFlag = -1
            }
        }
    },
    {
        .questId = 12, .actNumber = 2, .realmId = 3,
        .actTitleVN = "CHƯƠNG II · HOÀNG SA CỔ ĐẠO",
        .titleVN = "Huyết Chiến Thạch Lâm",
        .objectiveTextVN = "Đánh tan toán Hắc Diện khai quật tại Thạch Lâm Cổ Đạo",
        .summaryVN = "Ngăn chặn Hắc Diện Giáo đánh cắp mật thư cất giấu trong Thạch Lâm Cổ Đạo.",
        .objType = STORY_OBJ_DEFEAT_ENCOUNTER,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 4,
        .targetPosBase = { 94.10f, 0.0f, 150.0f },
        .spawnCount = 4, .spawnElement = 3, .spawnKind = MONSTER_ELITE_GUARD,
        .rewardGold = 240, .rewardQi = 140u,
        .rewardSkill1 = "BTBC_DIA_LIET_CHAN_BA",
        .rewardScrollSet = VH_SET_BAN_THACH_BAT_CUC_QUYEN,
        .rewardTamPhapId = -1, .rewardLoreId = 7, .rewardStoryFlag = SFLAG_ACT2_COMPLETED,
        .dialogueCount = 0
    },
    {
        .questId = 13, .actNumber = 2, .realmId = 3,
        .actTitleVN = "CHƯƠNG II · HOÀNG SA CỔ ĐẠO",
        .titleVN = "Khai Mở Tiên Thiên",
        .objectiveTextVN = "Đột phá Tiên Thiên Cảnh (mở đủ 7 ô Võ Học & ô Tâm Pháp Phụ)",
        .summaryVN = "Mật thư Thạch Lâm chỉ ra kẻ đầu độc Trần Mộc Bá hiện ẩn thân trên đỉnh tuyết Mẫu Sơn. Hãy đột phá Tiên Thiên Cảnh trước khi lên đường!",
        .objType = STORY_OBJ_BREAKTHROUGH,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = CULT_TIEN_THIEN,
        .targetPosBase = { 170.68f, 0.0f, 230.41f },
        .rewardGold = 260, .rewardQi = 100u,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },

    // =========================================================================
    // ACT III — HÀN SƠN TUYẾT ẢNH (MẪU SƠN · THỦY · HÀN ĐÀM TRÀ QUÁN)
    // =========================================================================
    {
        .questId = 14, .actNumber = 3, .realmId = 0,
        .actTitleVN = "CHƯƠNG III · HÀN SƠN TUYẾT ẢNH",
        .titleVN = "Đường Lên Mẫu Sơn",
        .objectiveTextVN = "Khởi hành tới Hàn Đàm Mẫu Sơn (Thủy) qua Dịch Trạm [F]",
        .summaryVN = "Tuyết trắng phủ kín đỉnh Mẫu Sơn — nơi Hàn Sương Cô Nương trấn giữ Thủy Mạch và nắm giữ phương thuốc giải Ngũ Độc Hàn Chưởng.",
        .objType = STORY_OBJ_TRAVEL_REALM,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 120, .rewardQi = 80u,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 15, .actNumber = 3, .realmId = 0,
        .actTitleVN = "CHƯƠNG III · HÀN SƠN TUYẾT ẢNH",
        .titleVN = "Kiếm Ảnh Băng Đàm",
        .objectiveTextVN = "Gặp Hàn Sương Cô Nương tại Hàn Đàm Trà Quán [F]",
        .summaryVN = "Hàn Sương Cô Nương từng là sư muội của Trần Mộc Bá ba mươi năm trước, nay quy ẩn trên đỉnh Mẫu Sơn.",
        .objType = STORY_OBJ_TALK_NPC,
        .targetNpcId = NPC_HAN_SUONG,
        .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 180, .rewardQi = 120u,
        .rewardSkill1 = "TTQP_PHA_LANG_QUYEN",
        .rewardSkill2 = "TTQP_THUY_KINH_QUYEN_THUAN",
        .rewardTamPhapId = TP_HAN_DAM_TINH_THUY,
        .rewardLoreId = 8, .rewardStoryFlag = SFLAG_LEARNED_POISON_LORE,
        .dialogueCount = 3,
        .dialogue = {
            {
                .speakerName = "Hàn Sương Cô Nương", .speakerTitle = "Hàn Thủy Các Chủ",
                .text = "Trần sư huynh... vẫn còn sống ở Bạch Khê Thôn sao? Năm xưa kẻ đánh lén huynh ấy bằng Ngũ Độc Hàn Chưởng chính là nhị sư huynh — người nay tự xưng Hắc Diện Tôn Giả!",
                .choiceCount = 0, .setStoryFlag = SFLAG_LEARNED_POISON_LORE
            },
            {
                .speakerName = "Hàn Sương Cô Nương", .speakerTitle = "Hàn Thủy Các Chủ",
                .text = "Thủy lấy nhu khắc cương. Ta truyền cho ngươi [Thủy Triều Quyền Pháp] khởi thức và [Hàn Đàm Tĩnh Thủy Quyết] để khắc chế hỏa lực điên cuồng của Hắc Diện Giáo.",
                .choiceCount = 0, .setStoryFlag = -1
            },
            {
                .speakerName = "Hàn Sương Cô Nương", .speakerTitle = "Hàn Thủy Các Chủ",
                .text = "Hãy tới Hồ Thiên Sơn đánh đuổi bọn tà đồ đang đóng băng Thủy Mạch, rồi tìm Cổ Bi Hàn Băng để học trọn tinh yếu.",
                .choiceCount = 0, .setStoryFlag = -1
            }
        }
    },
    {
        .questId = 16, .actNumber = 3, .realmId = 0,
        .actTitleVN = "CHƯƠNG III · HÀN SƠN TUYẾT ẢNH",
        .titleVN = "Giải Phong Thủy Mạch",
        .objectiveTextVN = "Dẹp tan Hắc Diện Hộ Pháp tại Hồ Thiên Sơn (Mẫu Sơn)",
        .summaryVN = "Bảo vệ Thủy Long Mạch và đoạt lại Băng Tâm Giải Độc Thảo cho Trần Mộc Bá.",
        .objType = STORY_OBJ_DEFEAT_ENCOUNTER,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 4,
        .targetPosBase = { 105.0f, 0.0f, 148.0f },
        .spawnCount = 4, .spawnElement = 0, .spawnKind = MONSTER_RANGED_CASTER,
        .rewardGold = 320, .rewardQi = 180u,
        .rewardSkill1 = "TTQP_BANG_TRIEU_DAO_HAI",
        .rewardScrollSet = VH_SET_THUY_TRIEU_QUYEN_PHAP,
        .rewardTamPhapId = -1, .rewardLoreId = 9, .rewardStoryFlag = SFLAG_ACT3_COMPLETED,
        .dialogueCount = 0
    },

    // =========================================================================
    // ACT IV — XÍCH DIỆM THIÊN KIẾP (LÝ SƠN · HỎA · VỌNG HỎA ĐỒN)
    // =========================================================================
    {
        .questId = 17, .actNumber = 4, .realmId = 2,
        .actTitleVN = "CHƯƠNG IV · XÍCH DIỆM THIÊN KIẾP",
        .titleVN = "Vượt Biển Tới Hỏa Sơn",
        .objectiveTextVN = "Khởi hành tới Xích Hỏa Sơn (Lý Sơn) qua Dịch Trạm [F]",
        .summaryVN = "Hắc Diện Giáo đang kích hoạt núi lửa Thới Lới để ép Hỏa Long Mạch phun trào. Cả vùng biển Lý Sơn chìm trong tro bụi.",
        .objType = STORY_OBJ_TRAVEL_REALM,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 160, .rewardQi = 100u,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 18, .actNumber = 4, .realmId = 2,
        .actTitleVN = "CHƯƠNG IV · XÍCH DIỆM THIÊN KIẾP",
        .titleVN = "Hỏa Sơn Luận Võ",
        .objectiveTextVN = "Gặp Xích Viêm Tôn Sư tại Vọng Hỏa Đồn (Lý Sơn) [F]",
        .summaryVN = "Xích Viêm Tôn Sư đang một mình chặn đường lên miệng núi lửa và sẽ thử thách công lực của ngươi.",
        .objType = STORY_OBJ_TALK_NPC,
        .targetNpcId = NPC_XICH_VIEM,
        .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 240, .rewardQi = 150u,
        .rewardSkill1 = "LHPT_XICH_DIEM_TRAC_CUOC",
        .rewardSkill2 = "LHPT_HOA_VU_HOI_PHONG_CUOC",
        .rewardTamPhapId = TP_LIET_DUONG_PHAN_HUYET,
        .rewardLoreId = 10, .rewardStoryFlag = -1,
        .dialogueCount = 2,
        .dialogue = {
            {
                .speakerName = "Xích Viêm Tôn Sư", .speakerTitle = "Xích Diệm Môn Chủ",
                .text = "Khí thế tốt lắm! Đã có Thủy-Thổ-Mộc hội tụ trong thân mà không loạn mạch — ngươi chính là hy vọng duy nhất phá tan Hắc Diện Giáo!",
                .choiceCount = 0, .setStoryFlag = -1
            },
            {
                .speakerName = "Xích Viêm Tôn Sư", .speakerTitle = "Xích Diệm Môn Chủ",
                .text = "Ta trao ngươi [Liệt Hỏa Phần Thiên Cước] cùng [Liệt Dương Phần Huyết Quyết]. Ngoài Cổng Tò Vò còn có một vị Cái Bang ẩn sĩ giữ bí kíp Giáng Long — nếu có duyên hãy ghé thỉnh giáo!",
                .choiceCount = 0, .setStoryFlag = -1
            }
        }
    },
    {
        .questId = 19, .actNumber = 4, .realmId = 2,
        .actTitleVN = "CHƯƠNG IV · XÍCH DIỆM THIÊN KIẾP",
        .titleVN = "Trấn Áp Miệng Núi Lửa",
        .objectiveTextVN = "Tiêu diệt Hắc Diện Hỏa Sứ tại Miệng Núi Lửa Lý Sơn",
        .summaryVN = "Phá vỡ tế đàn kích hỏa trên miệng núi lửa Thới Lới và đoạt lại Xích Hỏa Ngọc Ấn.",
        .objType = STORY_OBJ_DEFEAT_ENCOUNTER,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 5,
        .targetPosBase = { 112.0f, 0.0f, 136.0f },
        .spawnCount = 5, .spawnElement = 2, .spawnKind = MONSTER_ELITE_GUARD,
        .rewardGold = 420, .rewardQi = 240u,
        .rewardSkill1 = "LHPT_PHAN_THIEN_TOAN_PHONG",
        .rewardScrollSet = VH_SET_LIET_HOA_PHAN_THIEN_CUOC,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = SFLAG_ACT4_COMPLETED,
        .dialogueCount = 0
    },
    {
        .questId = 20, .actNumber = 4, .realmId = 2,
        .actTitleVN = "CHƯƠNG IV · XÍCH DIỆM THIÊN KIẾP",
        .titleVN = "Nhất Đại Tông Sư",
        .objectiveTextVN = "Đột phá Tông Sư Cảnh để sẵn sàng quyết chiến tại Kim Tuyệt Cốc",
        .summaryVN = "Bốn Long Mạch đã ổn định, chỉ còn Kim Mạch tại Phú Quốc nơi Hắc Diện Tôn Giả đích thân tọa trấn.",
        .objType = STORY_OBJ_BREAKTHROUGH,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = CULT_TONG_SU,
        .targetPosBase = { 144.0f, 0.0f, 105.0f },
        .rewardGold = 380, .rewardQi = 160u,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },

    // =========================================================================
    // ACT V — KIM CỐC QUYẾT CHIẾN (PHÚ QUỐC · KIM · SUỐI TRANH KIẾM ĐÌNH)
    // =========================================================================
    {
        .questId = 21, .actNumber = 5, .realmId = 4,
        .actTitleVN = "CHƯƠNG V · KIM CỐC QUYẾT CHIẾN",
        .titleVN = "Tới Suối Tranh Kiếm Đình",
        .objectiveTextVN = "Khởi hành tới Kim Tuyệt Cốc (Phú Quốc) qua Dịch Trạm [F]",
        .summaryVN = "Kiếm khí ngập trời tại Phú Quốc Kim Cốc — nơi diễn ra trận quyết chiến định đoạt vận mệnh võ lâm.",
        .objType = STORY_OBJ_TRAVEL_REALM,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 200, .rewardQi = 140u,
        .rewardTamPhapId = -1, .rewardLoreId = -1, .rewardStoryFlag = -1,
        .dialogueCount = 0
    },
    {
        .questId = 22, .actNumber = 5, .realmId = 4,
        .actTitleVN = "CHƯƠNG V · KIM CỐC QUYẾT CHIẾN",
        .titleVN = "Độc Cô Kiếm Ý",
        .objectiveTextVN = "Gặp Kiếm Lão Độc Cô tại Suối Tranh Kiếm Đình [F]",
        .summaryVN = "Kiếm Lão Độc Cô — người cuối cùng của Kim Kiếm Môn — đã chờ kẻ kế thừa Ngũ Hành suốt ba mươi năm.",
        .objType = STORY_OBJ_TALK_NPC,
        .targetNpcId = NPC_KIEM_LAO,
        .targetPoiBit = -1, .targetCount = 1,
        .rewardGold = 320, .rewardQi = 200u,
        .rewardSkill1 = "TCDK_LUU_TINH_THU",
        .rewardSkill2 = "TCDK_NHAT_KIEM_DOAN_THIEN",
        .rewardTamPhapId = TP_CANH_KIM_DOAN_COT,
        .rewardLoreId = 11, .rewardStoryFlag = -1,
        .dialogueCount = 2,
        .dialogue = {
            {
                .speakerName = "Kiếm Lão Độc Cô", .speakerTitle = "Kiếm Đình Ẩn Lão",
                .text = "Từ một kẻ vô danh nơi thôn nhỏ Bạch Khê, nay ngươi đã đứng trước Kiếm Đình với khí phách Tông Sư. Quả không uổng công lão Trần nuôi dưỡng!",
                .choiceCount = 0, .setStoryFlag = -1
            },
            {
                .speakerName = "Kiếm Lão Độc Cô", .speakerTitle = "Kiếm Đình Ẩn Lão",
                .text = "Nhận lấy [Thiên Cang Đoạn Kim Kiếm Pháp] và [Canh Kim Đoạn Cốt Kinh]. Phía trước Thạch Mạch Bạch Kim chính là Hắc Diện Tôn Giả — hãy chấm dứt ân oán ba mươi năm!",
                .choiceCount = 0, .setStoryFlag = -1
            }
        }
    },
    {
        .questId = 23, .actNumber = 5, .realmId = 4,
        .actTitleVN = "CHƯƠNG V · KIM CỐC QUYẾT CHIẾN",
        .titleVN = "Quyết Chiến Hắc Diện Tôn Giả",
        .objectiveTextVN = "Tiến vào Thạch Mạch Bạch Kim đánh bại Hắc Diện Tôn Giả!",
        .summaryVN = "Kẻ đứng sau toàn bộ biến cố Thất Tịch Huyết Nguyệt đang hoàn tất nghi thức Thái Cực Nghịch Chuyển. Hãy đánh bại hắn để trả lại thái bình cho giang hồ!",
        .objType = STORY_OBJ_DEFEAT_BOSS,
        .targetNpcId = 0, .targetPoiBit = -1, .targetCount = 1,
        .targetPosBase = { 132.0f, 0.0f, 92.0f },
        .bossVariant = 0, // BOSS_HAC_DIEN_TON_GIA
        .rewardGold = 1000, .rewardQi = 600u,
        .rewardScrollSet = VH_SET_THIEN_CANG_DOAN_KIM_KIEM,
        .rewardTamPhapId = TP_THAI_CUC_HON_NGUYEN,
        .rewardLoreId = -1, .rewardStoryFlag = SFLAG_ACT5_COMPLETED,
        .dialogueCount = 0
    }
};

static const StoryLoreEntry kLoreEntries[] = {
    { 0, "Bạch Khê Thôn Ký", "Chương I",
      "Ngôi thôn nhỏ nép mình bên thảo nguyên Sông Quao, quanh năm hoa đào nở rộ. Dân làng chỉ biết Trần Mộc Bá là một tiều phu tật nguyền hiền lành." },
    { 1, "Thanh Tâm Dẫn Khí Quyết", "Chương I",
      "Khẩu quyết nhập môn của Ngũ Hành Minh: 'Khí trầm đan điền, tâm tĩnh như thủy, dẫn linh khí thiên địa nhập kinh mạch, chớ nóng vội cầu thành'." },
    { 2, "Mặt Nạ Hắc Diện", "Chương I",
      "Sát thủ Hắc Diện Giáo đều đeo mặt nạ sắt đen không ngũ quan, hành sự tàn nhẫn, chuyên săn lùng năm mảnh Ngũ Hành Ngọc Ấn." },
    { 3, "Đêm Thất Tịch Huyết Nguyệt", "Chương I",
      "Ba mươi năm trước, năm vị Hộ Pháp Ngũ Hành Minh bị phản đồ đánh lén ngay trong đêm tế ấn. Đại trận tan vỡ, bí kíp thất lạc khắp ngũ phương." },
    { 4, "Bia Đá Tồi Tâm Chưởng", "Chương I",
      "Chưởng pháp hệ Mộc chú trọng đánh thẳng vào khí mạch, lấy bền thắng tốc, dùng sinh cơ thảo mộc nuôi dưỡng nội lực dài lâu." },
    { 5, "Mộc Mạch Hồi Sinh", "Chương I",
      "Sau khi Mộc Linh được thanh tẩy, thảo nguyên Sông Quao dịu lại. Mảnh ấn cát vàng rơi ra chỉ thẳng về Hoàng Thổ Đại Mạc." },
    { 6, "Bàn Thạch Cổ Đạo", "Chương II",
      "Thạch Lão Hán trụ lại Ốc Đảo Hoàng Sa suốt ba thập kỷ để canh giữ phần mộ tổ sư Bát Cực Quyền và ngăn Hắc Diện đào trộm ấn Thổ." },
    { 7, "Mật Thư Thạch Lâm", "Chương II",
      "Bức thư sáp đen ghi rõ: 'Độc Ngũ Độc trên thân Trần Mộc chỉ có Băng Tâm Thảo ở Mẫu Sơn mới hóa giải được — tuyệt đối không để chúng gặp Hàn Sương'." },
    { 8, "Chân Tướng Phản Đồ", "Chương III",
      "Hắc Diện Tôn Giả hóa ra chính là Nhị sư huynh năm xưa của Ngũ Hành Minh, vì si mê cấm thuật Thái Cực Nghịch Chuyển mà phản sư diệt môn." },
    { 9, "Hàn Thủy Tĩnh Tâm", "Chương III",
      "Thủy Triều Quyền Pháp vận dụng lực xoáy, sóng đẩy và chuyển pha hàn băng, lấy nhu chế cương, khắc chế tuyệt đối hỏa lực bạo liệt." },
    { 10, "Hỏa Ấn Lý Sơn", "Chương IV",
      "Miệng núi lửa Thới Lới cất giữ Hỏa Long Mạch. Hắc Diện Giáo toan mượn địa hỏa để luyện thành ma công trước khi tiến về Phú Quốc." },
    { 11, "Ngũ Hành Quy Nhất", "Chương V",
      "Kiếm Lão Độc Cô nhắn nhủ: 'Thái Cực chân chính không phải đoạt khí trời đất, mà là dung hòa Ngũ Hành tương sinh. Đạt tới cảnh giới này mới là đại tông sư'." }
};

int OWStoryData_GetQuestCount(void) {
    return (int)(sizeof(kStoryQuests) / sizeof(kStoryQuests[0]));
}

const StoryQuestDef *OWStoryData_GetQuest(int questId) {
    int n = OWStoryData_GetQuestCount();
    if (questId < 0 || questId >= n) return NULL;
    return &kStoryQuests[questId];
}

int OWStoryData_GetLoreCount(void) {
    return (int)(sizeof(kLoreEntries) / sizeof(kLoreEntries[0]));
}

const StoryLoreEntry *OWStoryData_GetLore(int loreId) {
    int n = OWStoryData_GetLoreCount();
    if (loreId < 0 || loreId >= n) return NULL;
    return &kLoreEntries[loreId];
}

const char *OWStoryData_GetSkillSourceHint(const char *skillName) {
    const VoHocSkillDef *def = VoHoc_FindByName(skillName);
    if (!def) return "Khám phá Cổ Bi hoặc đổi Tàn Quyển tại Luyện Đan Sư";
    switch (def->setId) {
        case VH_SET_TOI_TAM_CHUONG:
            return "Chương I (Sông Quao): Trần Mộc Bá & Cổ Bi Rừng Trúc";
        case VH_SET_NGU_DOC_THAN_CHUONG:
            return "Kỳ ngộ Sông Quao & Mẫu Sơn: Cổ Bi Độc Cốc ẩn";
        case VH_SET_BAN_THACH_BAT_CUC_QUYEN:
            return "Chương II (Ninh Thuận): Thạch Lão Hán & Cổ Bi Thạch Lâm";
        case VH_SET_THUY_TRIEU_QUYEN_PHAP:
            return "Chương III (Mẫu Sơn): Hàn Sương Cô Nương & Cổ Bi Hàn Đàm";
        case VH_SET_LIET_HOA_PHAN_THIEN_CUOC:
            return "Chương IV (Lý Sơn): Xích Viêm Tôn Sư & Cổ Bi Thới Lới";
        case VH_SET_GIANG_LONG_THAP_BAT_CHUONG:
            return "Kỳ ngộ Lý Sơn: Cái Bang Du Hiệp & Cổ Bi Cổng Tò Vò";
        case VH_SET_XICH_DUONG_LUU_TINH_CHUONG:
            return "Kỳ ngộ Lý Sơn: Cổ Bi Dung Nham (Khuyến nghị Tông Sư)";
        case VH_SET_THIEN_CANG_DOAN_KIM_KIEM:
            return "Chương V (Phú Quốc): Kiếm Lão Độc Cô & Cổ Bi Kiếm Đình";
        default:
            return "Ngộ Đạo tại Cổ Bi Ngũ Hành hoặc đổi Tàn Quyển";
    }
}

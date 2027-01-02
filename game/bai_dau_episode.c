#include "game/bai_dau_episode.h"

#include "audio/voice_system.h"
#include "character/modular_character.h"
#include "character/appearance_recipe.h"
#include "character/face_detail.h"
#include "character/player_profile.h"
#include "character/wardrobe_system.h"
#include "core/resource_manager.h"
#include "maps/map_manager.h"
#include "maps/worlds/bai_dau/bai_dau.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_quyen.h"
#include "story/story_loc.h"
#include "story/story_name_subst.h"
#include "story/story_novel.h"
#include "ui/ui_theme.h"

#include "raymath.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#define BAI_DAU_PROCESS_ID _getpid
#else
#include <unistd.h>
#define BAI_DAU_PROCESS_ID getpid
#endif

typedef enum {
    BEAT_CAKE, BEAT_MESSAGE, BEAT_MEET, BEAT_LESSON, BEAT_CARVER,
    BEAT_GUAVA, BEAT_NAME, BEAT_ROOT, BEAT_RIVER, BEAT_MASK, BEAT_NIGHT,
    BEAT_H2_DAWN, BEAT_H2_FESTIVAL, BEAT_H2_OLD_FERRY, BEAT_H2_NIGHT_FERRY,
    BEAT_H3_OAR_PREP, BEAT_H3_CROSSING, BEAT_H3_DAWN_MASK,
    BEAT_H4_ONG_DO, BEAT_H4_RESCUE,
    BEAT_H5_TROUGH, BEAT_H5_HOLLOWS, BEAT_H5_FAREWELL,
    BEAT_H6_ARRIVAL, BEAT_H6_PALACE, BEAT_H6_DUONG_TUC, BEAT_H6_ANCIENT_WELL,
    BEAT_H7_PARCEL, BEAT_H7_THUY_BA,
    BEAT_H8_KIM_PHONG,
    BEAT_H9_MACH_NUOC,
    BEAT_H10_ONG_HOE,
    BEAT_H11_HOA_DIEM,
    BEAT_H12_MOC_AM,
    BEAT_H13_TRA_LUOI, BEAT_H13_BAY_GAO,
    BEAT_H14_THANH_SAT, BEAT_H14_LO_REN, BEAT_H14_XOM_NHUOM, BEAT_H14_CO_LOA_LEAD,
    BEAT_COUNT
} EpisodeBeat;

typedef enum {
    SCENE_NONE, SCENE_CAKE, SCENE_MESSAGE, SCENE_SPAR, SCENE_CARVER, SCENE_TI,
    SCENE_GUAVA, SCENE_NAME, SCENE_SPROUT, SCENE_OINTMENT, SCENE_RIVER, SCENE_PAY,
    SCENE_DINNER, SCENE_MIRROR, SCENE_MASK, SCENE_YARD, SCENE_NIGHT, SCENE_H2_DAWN,
    SCENE_H2_FESTIVAL, SCENE_H2_OLD_FERRY, SCENE_H2_NIGHT_FERRY,
    SCENE_H3_OAR_PREP, SCENE_H3_CROSSING, SCENE_H3_DAWN_MASK,
    SCENE_H4_ONG_DO, SCENE_H4_RESCUE,
    SCENE_H5_TROUGH, SCENE_H5_HOLLOWS, SCENE_H5_FAREWELL,
    SCENE_H6_ARRIVAL, SCENE_H6_PALACE, SCENE_H6_DUONG_TUC, SCENE_H6_ANCIENT_WELL,
    SCENE_H7_PARCEL, SCENE_H7_THUY_BA,
    SCENE_H8_KIM_PHONG,
    SCENE_H9_MACH_NUOC,
    SCENE_H10_ONG_HOE,
    SCENE_H11_HOA_DIEM,
    SCENE_H12_MOC_AM,
    SCENE_H13_TRA_LUOI, SCENE_H13_BAY_GAO,
    SCENE_H14_THANH_SAT, SCENE_H14_LO_REN, SCENE_H14_XOM_NHUOM, SCENE_H14_CO_LOA_LEAD
} EpisodeScene;

static const char *const s_sceneIds[] = {
    [SCENE_NONE] = "",
    [SCENE_CAKE] = "scene_cake", [SCENE_MESSAGE] = "scene_message", [SCENE_SPAR] = "scene_spar",
    [SCENE_CARVER] = "scene_carver", [SCENE_TI] = "scene_ti", [SCENE_GUAVA] = "scene_guava",
    [SCENE_NAME] = "scene_name", [SCENE_SPROUT] = "scene_sprout", [SCENE_OINTMENT] = "scene_ointment",
    [SCENE_RIVER] = "scene_river", [SCENE_PAY] = "scene_pay", [SCENE_DINNER] = "scene_dinner",
    [SCENE_MIRROR] = "scene_mirror", [SCENE_MASK] = "scene_mask", [SCENE_YARD] = "scene_yard",
    [SCENE_NIGHT] = "scene_night", [SCENE_H2_DAWN] = "scene_h2_dawn",
    [SCENE_H2_FESTIVAL] = "scene_h2_festival", [SCENE_H2_OLD_FERRY] = "scene_h2_old_ferry",
    [SCENE_H2_NIGHT_FERRY] = "scene_h2_night_ferry",
    [SCENE_H3_OAR_PREP] = "scene_h3_oar_prep", [SCENE_H3_CROSSING] = "scene_h3_crossing",
    [SCENE_H3_DAWN_MASK] = "scene_h3_dawn_mask",
    [SCENE_H4_ONG_DO] = "scene_h4_ong_do", [SCENE_H4_RESCUE] = "scene_h4_rescue",
    [SCENE_H5_TROUGH] = "scene_h5_trough", [SCENE_H5_HOLLOWS] = "scene_h5_hollows",
    [SCENE_H5_FAREWELL] = "scene_h5_farewell",
    [SCENE_H6_ARRIVAL] = "scene_h6_arrival", [SCENE_H6_PALACE] = "scene_h6_palace",
    [SCENE_H6_DUONG_TUC] = "scene_h6_duong_tuc", [SCENE_H6_ANCIENT_WELL] = "scene_h6_ancient_well",
    [SCENE_H7_PARCEL] = "scene_h7_parcel", [SCENE_H7_THUY_BA] = "scene_h7_thuy_ba",
    [SCENE_H8_KIM_PHONG] = "scene_h8_kim_phong",
    [SCENE_H9_MACH_NUOC] = "scene_h9_mach_nuoc",
    [SCENE_H10_ONG_HOE] = "scene_h10_ong_hoe",
    [SCENE_H11_HOA_DIEM] = "scene_h11_hoa_diem",
    [SCENE_H12_MOC_AM] = "scene_h12_moc_am",
    [SCENE_H13_TRA_LUOI] = "scene_h13_tra_luoi", [SCENE_H13_BAY_GAO] = "scene_h13_bay_gao",
    [SCENE_H14_THANH_SAT] = "scene_h14_thanh_sat", [SCENE_H14_LO_REN] = "scene_h14_lo_ren",
    [SCENE_H14_XOM_NHUOM] = "scene_h14_xom_nhuom", [SCENE_H14_CO_LOA_LEAD] = "scene_h14_co_loa_lead",
};

typedef struct {
    float start;
    const char *speaker;
    const char *line;
} Caption;

typedef struct {
    EpisodeScene kind;
    BaiDauAnchor anchor;
    float duration;
    Caption captions[6];
} SceneDef;

static const SceneDef s_scenes[] = {
    { SCENE_CAKE, BAI_DAU_CAKE, 9.0f, {
        {0.2f, "Bà Chín", "Bà còn thiếu một chiếc."},
        {2.7f, "Bà Lựu", "Thiếu cho ai?"},
        {5.4f, "Bà Chín", "Bà cứ cầm lấy. Biết đâu lát nữa lại nhớ ra."},
    } },
    { SCENE_MESSAGE, BAI_DAU_CAKE, 8.0f, {
        {0.2f, "Bà Chín", "Đi hái giúp bà một giỏ lá gai cho hội làng. Xong việc bà trả hai chục đồng."},
        {4.8f, "Đực", "Ông Từ muốn hỏi mày có muốn học võ không đấy."},
    } },
    { SCENE_SPAR, BAI_DAU_TRAINING, 8.0f, {
        {0.1f, "Ông Từ", "Đấm ta một quyền."},
        {2.5f, "A Bá", "Cháu vừa đánh hụt…"},
        {4.5f, "Ông Từ", "Võ học bắt đầu từ cách đứng. Sáng mai ra sân đình."},
    } },
    { SCENE_CARVER, BAI_DAU_WORKSHOP_PORCH, 9.5f, {
        {0.2f, "A Bá", "Ông đang đẽo mặt ai vậy?"},
        {2.8f, "Ông Phác", "Chưa biết. Có khi gỗ nó biết trước cả người đẽo nó."},
        {6.2f, "Ông Phác", "Thứ biết nói chưa chắc đã có miệng. Thứ biết nhìn chưa chắc đã có mắt."},
    } },
    { SCENE_TI, BAI_DAU_STREAM, 7.0f, {
        {0.2f, "Tí", "Anh Bá! Em đánh rơi sáo trúc ở đồi đá."},
        {3.8f, "Tí", "Cây ổi trên ấy biết cười. Để em chỉ anh."},
    } },
    { SCENE_GUAVA, BAI_DAU_GUAVA, 7.0f, {
        {0.8f, "Tí", "Anh thử gãi gốc cây xem."},
        {3.3f, "Tí", "Ma gì mà bé thế?"},
        {5.2f, "???", "Ai bảo ta bé?"},
    } },
    { SCENE_NAME, BAI_DAU_GUAVA, 11.0f, {
        {0.2f, "???", "Ta từng nghe rất nhiều tiếng người. Rồi tất cả đều im lặng."},
        {4.4f, "A Bá", "Tạm gọi ngươi là Tiểu Linh đi."},
        {7.9f, "Tiểu Linh", "Đến khi nào ta nhớ lại tên mình nhé."},
    } },
    { SCENE_SPROUT, BAI_DAU_ENCOUNTER, 8.0f, {
        {0.35f, "Tiểu Linh", "Nó vẫn còn sống."},
        {3.0f, "Tí", "Thế nó đâu rồi?"},
        {5.3f, "Tiểu Linh", "Nó đang ngủ."},
    } },
    { SCENE_OINTMENT, BAI_DAU_DINH, 7.5f, {
        {0.2f, "Ông Từ", "Đấm vào rễ cây rồi đấy à? Cầm lọ thuốc mỡ mà xoa tay."},
        {4.6f, "Ông Từ", "Trên đồi còn gặp gì khác không?"},
    } },
    { SCENE_RIVER, BAI_DAU_RIVER, 19.5f, {
        {0.2f, "Bà Lựu", "Con cò lặn lội bờ sông…"},
        {3.0f, "Tiểu Linh", "Nàng về nuôi cái cùng con…"},
        {6.0f, "Người lái đò", "Bà cứ để phần tôi. Chuyến này xuôi bến về, tôi ăn liền hai chiếc."},
        {11.2f, "Bà Lựu", "Bà còn nhớ cả vết mẻ ở răng ông ấy. Sao bà lại quên mất tên ông ấy rồi?"},
        {16.4f, "Bà Lựu", "Để phần ông thêm lần nữa vậy."},
    } },
    { SCENE_PAY, BAI_DAU_CAKE, 6.0f, {
        {0.15f, "Bà Chín", "Giỏ lá đẹp lắm. Đây, hai chục đồng như đã hẹn."},
    } },
    { SCENE_DINNER, BAI_DAU_HOME_DOOR, 11.0f, {
        {0.2f, "A Bá", "Mấy đứa có ai nhớ tên thật của ông lái đò nhà bà Lựu không?"},
        {4.5f, "Còi", "Ngoài chợ người ta toàn gọi là ông Ba lái đò thôi."},
        {7.8f, "Hạnh", "A Bá, Đực! Sang với cha tôi. Ông cứ bảo có người lạ trong gương."},
    } },
    { SCENE_MIRROR, BAI_DAU_WORKSHOP_MIRROR, 8.0f, {
        {0.2f, "Ông Phác", "Ghé mắt xem hộ ta thằng cha nào đang ngồi trong gương."},
        {3.4f, "Đực", "Trong gương là mặt ông mà."},
        {5.6f, "Ông Phác", "Không phải ta."},
    } },
    { SCENE_MASK, BAI_DAU_WORKSHOP_MASK, 12.0f, {
        {1.0f, NULL, "Cộc. Cộc. Cộc."},
        {4.0f, "Tiểu Linh", "A Bá… đừng chạm vào nó."},
        {6.1f, "Giọng ông Phác", "Hạnh ơi… cha ở đây mà…"},
        {9.2f, NULL, "Ông Phác vẫn ngồi im bên kia gian nhà. Chị Hạnh không hề ngoảnh lại."},
    } },
    { SCENE_YARD, BAI_DAU_HOME_YARD, 9.5f, {
        {0.3f, "Tiểu Linh", "Có thứ võ công nào làm cho người ta hết đau không?"},
        {4.0f, "A Bá", "Nếu gặp người chịu dạy, ta sẽ học."},
        {7.1f, NULL, "Tiếng trống vọng từ phía đình."},
    } },
    { SCENE_NIGHT, BAI_DAU_HOME_WINDOW, 30.0f, {
        {0.3f, NULL, "Tùng."},
        {5.4f, "Tiểu Linh", "Còn một người nữa."},
        {14.9f, "Tiểu Linh", "Lần trước ta nghe tiếng trống thế này, sau mỗi tiếng lại có một người biến mất."},
        {20.2f, "Ông Từ", "Người về đất, bóng về cây. Ai còn nợ một lời thì đừng vội đi xa."},
        {24.1f, "Ông Từ", "Ngủ đi, A Bá. Mai còn phải học võ."},
        {27.2f, "A Bá", "Tiểu Linh."},
    } },
    { SCENE_H2_DAWN, BAI_DAU_WORKSHOP_PORCH, 17.0f, {
        {0.2f, NULL, "Sáng hôm sau, sương trên sông Chu chưa tan. Cả sáu chiếc mặt nạ vẫn nằm nguyên trên bàn thợ mộc."},
        {3.8f, "A Bá", "Chị Hạnh, ông Phác đâu rồi?"},
        {6.4f, "Chị Hạnh", "Ông Phác nào? Ngôi nhà này từ trước tới nay làm gì có người cha nào làm thợ mộc?"},
        {10.2f, "Đực", "Mày nói lạ thế Bá. Tao ở làng này mấy năm chưa từng nghe tên ai là ông Phác."},
        {13.6f, "Tiểu Linh", "A Bá… chỉ còn chúng ta nhớ ông ấy thôi."},
    } },
    { SCENE_H2_FESTIVAL, BAI_DAU_FESTIVAL_STAGE, 13.5f, {
        {0.2f, "A Mây", "Trên tấm ván than ghi: Bến cũ dưới cây đa ôm cây thị. Năm mặt đã thành, mặt thứ sáu không khai nhãn."},
        {5.2f, "A Mây", "Chớ gọi người qua sông bằng tên người sống. Tôi ghi tên ông Phác vào sổ rồi — để không ai quên được nữa."},
        {9.6f, "Tiểu Linh", "Đi bến cũ thôi A Bá!"},
    } },
    { SCENE_H2_OLD_FERRY, BAI_DAU_OLD_FERRY, 14.5f, {
        {0.2f, "Lão Sầm", "Khúc gỗ mít rỗng ruột dạt ở Bãi Cồn Mía. Dưới bậc đá thứ sáu vẫn còn thứ người xưa đánh rơi."},
        {5.0f, "A Bá", "Một chiếc thẻ gỗ sáu lỗ… một mặt khắc bông hoa năm cánh giống dấu đo trên cột nhà chị Hạnh!"},
        {9.8f, "Tiểu Linh", "Trong thẻ gỗ có tiếng người khóc. Ông Phác vẫn còn ở đâu đó gần đây!"},
    } },
    { SCENE_H2_NIGHT_FERRY, BAI_DAU_OLD_FERRY, 15.0f, {
        {0.2f, NULL, "Sợi chỉ đỏ từ lỗ thứ sáu căng thẳng về phía bến cũ. Bên kia sông hiện ra một Bãi Dâu rực sáng ánh đèn."},
        {5.4f, "A Mây", "Đừng bước lên đò! Trên thẻ gỗ vừa hiện thêm chữ: Con… chớ đến bến cũ."},
        {10.4f, "Giọng ông Phác", "Chạy đi, cháu… đừng gọi tên ta trên bến này!"},
    } },
    { SCENE_H3_OAR_PREP, BAI_DAU_OLD_FERRY, 13.0f, {
        {0.2f, "Lão Sầm", "Cầm lấy mái chèo nứt này. Trước kia chồng bà Lựu thuận tay trái, chỉ dùng đúng chiếc chèo này."},
        {5.0f, "Chị Hạnh", "Cầm theo con dao mũi cong của cha tôi… nếu gặp ông ấy, bảo tôi vẫn giữ chiếc áo nâu."},
        {9.2f, "Ông Từ", "Buộc dây gai vào cổ tay. Sang bên kia, chỉ hỏi việc đã cùng làm — tuyệt đối đừng gọi tên nhau."},
    } },
    { SCENE_H3_CROSSING, BAI_DAU_OLD_FERRY, 16.5f, {
        {0.2f, NULL, "Đêm hội thứ hai, chuyến đò lướt qua sương trắng sang Bãi Dâu ký ức. Sau ngõ mộc, ông Phác thật đang khắc từng tấm ván để khỏi quên con gái."},
        {6.2f, "Ông Phác", "Một khách lạ mang túi mảnh gỗ đặt đẽo bộ mặt nạ. Đêm trước hội, tiếng trống xóa bóng ta trong gương rồi nhốt ta ở đây."},
        {11.6f, "Ông Phác", "Chiếc mặt nạ thứ sáu không phải ta! Mang con dao về cho Hạnh, ngày mai ta sẽ thử lại."},
    } },
    { SCENE_H3_DAWN_MASK, BAI_DAU_WORKSHOP_PORCH, 14.0f, {
        {0.2f, "Ông Từ", "Nhìn kỹ chiếc mặt nạ thứ sáu đi… thớ gỗ đang hiện ra khuôn mặt của chính mày đấy, A Bá."},
        {5.2f, "Bà Chín", "Ủa A Bá? Mày vừa ăn sáng dưới bếp nhà bà xong, sao giờ đã đứng ở sân đình?"},
        {9.8f, "Ông Từ", "Hôm nay cấm tuyệt đối không được nổi trống chầu!"},
    } },
    { SCENE_H4_ONG_DO, BAI_DAU_RIVER, 14.5f, {
        {0.2f, "Bà Lựu", "Dấu khắc dưới lớp vải cũ trên mái chèo… hồi mới cưới bà nhờ ông Phác khắc hộ để khỏi lẫn với lão Sầm."},
        {5.2f, "Lão Sầm", "Độ! Hắn tên là Độ!"},
        {8.6f, "Bà Lựu", "Ông Độ… Gửi ông chiếc bánh gai này. Bảo ông ấy bà biết đường về nhà rồi, đừng lo cho bà nữa."},
    } },
    { SCENE_H4_RESCUE, BAI_DAU_OLD_FERRY, 17.5f, {
        {0.2f, NULL, "Ông Độ chèo chuyến đò cuối. Theo nhịp phách gỗ của A Mây, năm chiếc mặt nạ trở về vị trí; kẻ vô diện vẽ chiếc ghế thấp rồi tan thành ánh sáng gỗ."},
        {6.8f, "Ông Phác", "Trong nút chỉ đỏ có một mũi tên đồng ba cạnh khắc dấu lông chim… không phải đồ của làng mình."},
        {12.2f, "Ông Từ", "Nhựa đen cũng xuất hiện trên đồi đá rồi. Trước khi đi Lam Kinh, theo ta lên núi Mắt Rồng một chuyến."},
    } },
    { SCENE_H5_TROUGH, BAI_DAU_DRAGON_EYE_STREAM, 13.0f, {
        {0.2f, "Ông Từ", "Máng nước tre tắc hết rồi. Nhìn dấu guốc sứt gót trên bùn kia — có người vừa đi ngược khe lên núi."},
        {5.4f, "A Bá", "Lại là nhựa đen bám quanh rễ cây! Chúng ta lên hai hốc đá xem sao."},
        {9.2f, "Tiểu Linh", "Nước trên đỉnh đang bị thứ gì đó chặn lại!"},
    } },
    { SCENE_H5_HOLLOWS, BAI_DAU_DRAGON_EYE_HOLLOWS, 16.5f, {
        {0.2f, "Người Chép Chuyện", "Ta là người chép chuyện. Chính ta đưa khúc gỗ mít cho ông Phác và đặt cây mọc ngược vào hốc tây để thử xem tinh linh có tách khỏi nhựa đen được không."},
        {6.8f, "Ông Từ", "Đây là am đá cũ nơi bác Lê Mộc từng dạy ta võ. Dấu lông chim trên mảnh gỗ hình thoi giống hệt mũi tên đồng!"},
        {12.0f, "A Bá", "Dòng nước thông rồi — cả hai hốc mắt rồng đều sáng ngang nhau!"},
    } },
    { SCENE_H5_FAREWELL, BAI_DAU_DINH, 14.0f, {
        {0.2f, "Ông Từ", "Khá lắm. Công phu tầm thường ấy đủ để mày bước ra khỏi bãi bồi rồi."},
        {4.8f, "Ông Từ", "Cầm lấy bức thư này đến chợ ngoài Lam Kinh tìm bác Ninh ở tiệm đồ cổ."},
        {9.4f, "A Mây", "Sáng mai chúng ta qua Lam Sơn lộ. Đi thôi A Bá, Tiểu Linh!"},
    } },
    { SCENE_H6_ARRIVAL, LAM_KINH_OUTER_MARKET, 15.0f, {
        {0.2f, "Bác Ninh", "Thư của ông Từ à? Mảnh gỗ khắc dấu lông chim này giống hệt bọc hàng gửi tới mùa mưa năm ngoái — bác Thuyên đối diện có lấy một chiếc mõ gỗ bị nứt."},
        {6.4f, NULL, "Từ xưởng nhạc cụ đối diện vang lên tiếng chiêng không người đánh, rồi tiếng cười rỗng như vọng từ đáy bình."},
        {11.0f, "Bà Đoan", "Trời tối rồi, hai cháu sang nhà trọ bên giếng nghỉ tạm đi."},
    } },
    { SCENE_H6_PALACE, LAM_KINH_PALACE, 15.0f, {
        {0.2f, "Liên", "Cẩn thận! Cây búa vừa tự gõ bật chốt xà mái hiên Chính Điện! Cảm ơn cậu giữ kịp thanh gỗ lim."},
        {5.6f, "Duy", "Cháu lỡ gõ chiếc mõ nứt của bác Thuyên sáu hôm trước để trêu bọn trẻ… từ đó âm thanh trong ngõ cứ bị nuốt mất rồi thả chỗ khác!"},
        {11.0f, "A Mây", "Nó đang chạy về phía vườn cổ thụ và bãi gỗ phường thợ!"},
    } },
    { SCENE_H6_DUONG_TUC, LAM_KINH_TIMBER_YARD, 15.0f, {
        {0.2f, "Bà Sương", "Cậu ra đòn toàn nín thở. Học Dưỡng Tức trước đã — giữ hơi thở đều thì thế đứng mới không gãy."},
        {5.6f, "Bác Ninh", "Con tinh linh hai tai dài mang lõi gỗ hổ phách kia là Mộc Âm! Nó ăn và dời âm thanh theo nhịp năm tiếng gõ."},
        {11.0f, "Tiểu Linh", "Nó trượt vào xe chum hướng về Cầu Bạch và Giếng Cổ rồi!"},
    } },
    { SCENE_H6_ANCIENT_WELL, LAM_KINH_ANCIENT_WELL, 18.0f, {
        {0.2f, "Tiểu Linh", "Mộc Âm! Hoàn thành nốt hai nhịp cuối đi!"},
        {4.2f, NULL, "Mộc Âm gõ nốt hai nhịp rồi chìm xuống đáy giếng. Mũi tên đồng rung lên; dưới làn nước xanh thẫm hiện bóng một lưỡi kiếm không chuôi."},
        {10.6f, "Tiếng vọng đáy giếng", "Mới tìm được lưỡi. Còn thiếu chuôi."},
        {14.2f, NULL, "Bên ngoài rặng cây, một người đi ngang để lại bọc vải buộc thẻ gỗ có dấu lông chim."},
    } },
    { SCENE_H7_PARCEL, LAM_KINH_ANTIQUE_SHOP, 13.0f, {
        {0.2f, "Bác Ninh", "Trong bọc vải là vật đá giữ tiếng nước, vành đồng có hai lỗ nhỏ."},
        {5.2f, "Bác Khuê", "Lối nước ngoài vườn cổ thụ có một bể lắng cũ — tấm gỗ ở đó hay rung dù nước chảy ít."},
        {9.6f, "A Bá", "Ta gửi lá thư đầu tiên về Bãi Dâu trước rồi qua sân tập."},
    } },
    { SCENE_H7_THUY_BA, LAM_KINH_TIMBER_YARD, 13.0f, {
        {0.2f, "Bà Sương", "Dẫn Khí không phải gồng cứng. Cho hơi chảy qua cổ tay thành mặt sóng thấp: Thủy Ba Chưởng."},
        {6.2f, "Bà Sương", "Hết sức thì vận Dưỡng Khí mà lấy lại hơi, đừng đứng há miệng chờ đòn."},
    } },
    { SCENE_H8_KIM_PHONG, LAM_KINH_MUSIC_SHOP, 13.0f, {
        {0.2f, "Duy", "Cháu chỉ gõ thử gỗ mít thôi, tiếng lại chạy tận góc khác."},
        {4.8f, "Bác Thuyên", "Cái mõ cũ chưa biết chủ muốn sửa tới đâu, cứ giữ nguyên vết nứt."},
        {9.2f, "Bà Sương", "Kim Phong Quyền đi thẳng và hẹp — phải nhìn cả phía sau mục tiêu."},
    } },
    { SCENE_H9_MACH_NUOC, LAM_KINH_OLD_GARDEN, 14.0f, {
        {0.2f, "Cẩn", "Ta là người để gói vải ở giếng. Trong hòm khô tự dưng vang tiếng nước nên đem tới bác Ninh."},
        {6.4f, "Liên", "Lành an toàn rồi. Đường nước dưới rừng lim đã khơi xong."},
        {10.2f, "Bà Sương", "Biết đứng vững bằng Thổ Chấn Cước và che thân bằng Ngũ Hành Hộ Thể mới đi xa được."},
    } },
    { SCENE_H10_ONG_HOE, LAM_KINH_HOE_HOUSE, 13.5f, {
        {0.2f, "Ông Hòe", "Nghe không phải chỉ bằng tai. Chỗ gỗ rung mà không có tiếng thì ghi riêng ra."},
        {5.8f, "Vinh", "Ba con vật khớp gỗ đã tách giữ riêng trong kho, miếng gỗ tròn kẹp giấy đánh dấu rồi."},
        {9.8f, "Bà Sương", "Mộc Đằng Chưởng giữ chân ngắn thôi, nhớ thu tay kịp."},
    } },
    { SCENE_H11_HOA_DIEM, LAM_KINH_FESTIVAL_YARD, 13.5f, {
        {0.2f, "A Bá", "Mận ơi, về với bố! Đừng chạy theo tiếng vọng nữa."},
        {5.4f, "A Mây", "Dưới góc tây sân hội có vòng gỗ ba chốt kê trên phiến đá nghiêng."},
        {9.4f, "Bà Sương", "Hỏa Diễm Quyền là chiêu thứ năm. Học đủ bảy kỹ năng Ngũ Hành Quyền rồi, đừng đánh quá tay."},
    } },
    { SCENE_H12_MOC_AM, LAM_KINH_FESTIVAL_YARD, 14.5f, {
        {0.2f, "Duy", "Cái mõ mới cháu khoét miệng để đỡ Mộc Âm. Hỏng tiếng dài nhưng vẫn dùng làm ống đựng dùi được!"},
        {6.2f, "Bác Thuyên", "Nó chọn hộc đựng dùi cạnh cửa sổ rồi, để nó nghe thấy tiếng của chính mình."},
        {10.6f, "Ông Bường", "Tay lưới mượn của chị tôi không chịu trả lại được… nhờ hai người giúp với."},
    } },
    { SCENE_H13_TRA_LUOI, LAM_KINH_KAPOK_FERRY, 14.0f, {
        {0.2f, "Bà Lý", "Ngón út ngoéo nhau, hai người chung tay áo, người thứ ba tự tay vén chiếu."},
        {5.8f, "Ông Bường", "Của chị đây. Em trả."},
        {9.8f, "Bà Hến", "Mai tao sang ăn cơm. Lần này lưới về tới tận nhà rồi."},
    } },
    { SCENE_H13_BAY_GAO, LAM_KINH_TIMBER_YARD, 14.5f, {
        {0.2f, "Bà Sương", "Ai hỏi, cứ nhận đã học Ngũ Hành Quyền sơ cấp với Sương ở phường thợ Lam Kinh."},
        {5.8f, "Bác Ninh", "Lật mặt trái tờ giấy giao hàng lên: vết lõm trên mũi tên khớp đường sứt ở bến Cổ Loa."},
        {10.6f, "Ông Bường", "Chiều nay nhà ta đóng cửa. Từ bé đến giờ, chị ta chưa được làm thanh sắt lần nào."},
    } },
    { SCENE_H14_THANH_SAT, LAM_KINH_HEN_HOUSE, 14.5f, {
        {0.2f, "Bà Hến", "Mày bảo kiếm nhà tao ngắn bè như dao phạt cỏ! Ăn được là mừng rồi, đỡ nặng!"},
        {5.8f, "Tiểu Linh", "Ta không có nuốt nước bọt! Nhưng nửa miếng mía còn lại ta xin nhé."},
        {10.4f, "A Bá", "Trò diễn nhỏ của hai chị em, rốt cuộc đã trả lại đúng chỗ của nó."},
    } },
    { SCENE_H14_LO_REN, LAM_KINH_SMITHY, 13.0f, {
        {0.2f, "Bác Dần", "Biết dừng là được. Đệm khâu xong rồi, nợ này tính sang công gánh nước."},
        {5.6f, "Liên", "Miếng gỗ tròn và ba con vật khớp vẫn yên trong kho; hội chưa chốt ngày mở lại."},
        {9.6f, "Duy", "A Bá nhìn này, Mộc Âm nằm ngay ngắn cạnh xác ve trên bậu cửa sổ."},
    } },
    { SCENE_H14_XOM_NHUOM, LAM_KINH_INDIGO_LANE, 14.5f, {
        {0.2f, "Dì Tía", "Chừa rộng ở nách với lưng, đi xa ăn béo lên vẫn mặc vừa."},
        {4.8f, "Bà Sương", "Lam Sơn Bố Y chỉ là bộ vải bố nhuộm chàm bình thường thôi, dễ giặt khó rách. Đừng có thần hóa nó."},
        {10.4f, "Tiểu Linh", "Mùi giống nhà ông Hòe! Trông như cái chum biết đi."},
    } },
    { SCENE_H14_CO_LOA_LEAD, LAM_KINH_CARGO_WHARF, 15.0f, {
        {0.2f, "Bà Đoan", "Nhớ giã tôm vừa quánh, lật đúng một lần rồi về kể cho Tư."},
        {4.8f, "A Mây", "Ta còn chép nốt bản nhạc của bác Thuyên và ông Hòe. Hẹn gặp nhau ở Cổ Loa nhé."},
        {9.6f, "Cẩn", "Ở bến hàng Cổ Loa có một ông thợ đúc đồng già kém mắt, sờ khuôn nghe tiếng biết đồng non đồng già. Lên đấy đừng tìm tường đồng vách sắt — thành đất đấy."},
    } },
};

static const char *const s_beatIds[BEAT_COUNT] = {
    "b1c1e1_q01_banh_gai", "b1c1e1_q02_loi_nhan_cua_duc",
    "b1c1e1_q03_ong_lao_trong_dinh", "b1c1e1_q04_tho_thien_cong_phu",
    "b1c1e1_q05_nguoi_deo_mat_na", "b1c1e1_q06_cay_oi_biet_cuoi",
    "b1c1e1_q07_dat_ten_tieu_linh", "b1c1e1_q08_sinh_vat_re_cay",
    "b1c1e1_q09_ben_song_chu", "b1c1e1_q10_chiec_mat_na_thu_sau",
    "b1c1e1_q11_dem_khong_trang", "b1c1e2_q01_nguoi_tho_moc_bi_quen",
    "b1c1e2_q02_doan_tro_xuan_pha", "b1c1e2_q03_ben_do_cu", "b1c1e2_q04_dem_ben_do_cu",
    "b1c1e3_q01_mai_cheo_cu", "b1c1e3_q02_qua_song_ky_uc", "b1c1e3_q03_khuon_mat_a_ba",
    "b1c1e4_q01_ten_that_ong_do", "b1c1e4_q02_dieu_mua_vo_dien",
    "b1c1e5_q01_khe_nuoc_mat_rong", "b1c1e5_q02_hai_ho_mat_rong", "b1c1e5_q03_thu_gioi_thieu_lam_kinh",
    "b1c1e6_q01_lam_son_lo", "b1c1e6_q02_chinh_dien_lam_kinh", "b1c1e6_q03_duong_tuc_ba_suong", "b1c1e6_q04_gieng_co_lam_kinh",
    "b1c1e7_q01_goi_vai_va_bac_khue", "b1c1e7_q02_thuy_ba_chuong",
    "b1c1e8_q01_mo_cu_va_kim_phong",
    "b1c1e9_q01_mach_nuoc_va_can",
    "b1c1e10_q01_ong_hoe_va_moc_dang",
    "b1c1e11_q01_hoa_diem_va_san_hoi",
    "b1c1e12_q01_moc_am_chon_cho",
    "b1c1e13_q01_tra_luoi_ben_cay_gao", "b1c1e13_q02_bay_gao_va_ban_in",
    "b1c1e14_q01_thanh_sat_an_mia", "b1c1e14_q02_lo_ren_va_kho_go",
    "b1c1e14_q03_xom_nhuom_va_lam_son_bo_y", "b1c1e14_q04_cha_tom_va_dau_moi_co_loa",
};

static const BaiDauAnchor s_restartAnchor[BEAT_COUNT] = {
    BAI_DAU_CAKE, BAI_DAU_CAKE, BAI_DAU_CAKE, BAI_DAU_TRAINING,
    BAI_DAU_DINH, BAI_DAU_CAKE, BAI_DAU_GUAVA, BAI_DAU_GUAVA,
    BAI_DAU_ENCOUNTER, BAI_DAU_CAKE, BAI_DAU_HOME_YARD, BAI_DAU_HOME_YARD,
    BAI_DAU_FESTIVAL_STAGE, BAI_DAU_OLD_FERRY, BAI_DAU_OLD_FERRY,
    BAI_DAU_OLD_FERRY, BAI_DAU_OLD_FERRY, BAI_DAU_WORKSHOP_PORCH,
    BAI_DAU_RIVER, BAI_DAU_OLD_FERRY,
    BAI_DAU_DRAGON_EYE_STREAM, BAI_DAU_DRAGON_EYE_HOLLOWS, BAI_DAU_DINH,
    LAM_KINH_WOOD_BRIDGE, LAM_KINH_WHITE_BRIDGE, LAM_KINH_TIMBER_YARD, LAM_KINH_ANCIENT_WELL,
    LAM_KINH_ANTIQUE_SHOP, LAM_KINH_TIMBER_YARD,
    LAM_KINH_MUSIC_SHOP,
    LAM_KINH_OLD_GARDEN,
    LAM_KINH_HOE_HOUSE,
    LAM_KINH_FESTIVAL_YARD,
    LAM_KINH_FESTIVAL_YARD,
    LAM_KINH_KAPOK_FERRY, LAM_KINH_TIMBER_YARD,
    LAM_KINH_HEN_HOUSE, LAM_KINH_SMITHY,
    LAM_KINH_INDIGO_LANE, LAM_KINH_CARGO_WHARF,
};

typedef enum {
    ASSET_CAKE, ASSET_CAKE_OPEN, ASSET_MASK_1, ASSET_MASK_2, ASSET_MASK_3,
    ASSET_MASK_4, ASSET_MASK_5, ASSET_MASK_HEWN, ASSET_MASK_SIXTH, ASSET_SPIRIT,
    ASSET_ROOT, ASSET_SPROUT, ASSET_FLUTE, ASSET_BASKET, ASSET_BASKET_FILLED,
    ASSET_GAI, ASSET_BOAT, ASSET_ROBE,
    ASSET_PROP_MIRROR, ASSET_PROP_LANTERN, ASSET_PROP_INCENSE_STICK, ASSET_PROP_OINTMENT,
    ASSET_COUNT
} AssetId;

static const char *const s_modelPaths[ASSET_COUNT] = {
    "story/book01/banh_gai_wrapped", "story/book01/banh_gai_open", "story/book01/mask_joy", "story/book01/mask_anger",
    "story/book01/mask_sorrow", "story/book01/mask_fear", "story/book01/mask_surprise", "story/book01/mask_sixth_noon",
    "story/book01/mask_sixth_night", "story/book01/tieu_linh", "story/book01/root_creature", "story/book01/root_sprout",
    "story/book01/ti_bamboo_flute", "story/book01/gai_basket", "story/book01/gai_basket_filled",
    "story/book01/gai_cluster", "story/book01/song_chu_boat", "story/book01/procession_robe",
    "props/bronze_mirror", "props/lantern", "props/incense_stick", "props/ointment_jar_closed",
};

typedef enum {
    CAST_ONG_TU, CAST_BA_CHIN, CAST_BA_LUU, CAST_ONG_PHAC,
    CAST_HANH, CAST_DUC, CAST_COI, CAST_TU, CAST_TI, CAST_COUNT
} CastId;

typedef struct {
    const char *body;
    const char *head; // Optional Tier-3 MODULAR_SLOT_HEAD archetype (auto-fallback if absent)
    const char *shirt;
    const char *pants;
    const char *hair;
    const char *eyebrows;
    const char *beard;
    const char *hat;
    float height;
    int skinToneIdx;
    int hairColorIdx;
    int faceDetailId;
    float morphs[FACE_MORPH_COUNT];
    Color shirtTint;
    Color pantsTint;
    Color fallbackFabric;
} CastDef;

static const CastDef s_castDefs[CAST_COUNT] = {
    [CAST_ONG_TU] = {
        "male_body", "head_m_elder", "ao_so_nhap_nam", "quan_so_nhap_1",
        "toc_mh_bui_co_trang", NULL, "rau_tien_ong", NULL, 1.65f,
        3, 5, FACE_DETAIL_ELDER,
        {-0.10f, -0.15f, 0.10f, -0.20f, -0.20f, -0.10f, 0.22f, 0.10f, 0.0f, -0.10f, 0.72f},
        {138, 108, 84, 255}, {92, 82, 74, 255}, {107, 77, 53, 255}
    },
    [CAST_BA_CHIN] = {
        "female_body", "head_f_village", "ao_so_nhap_nam", "quan_so_nhap_1",
        "toc_mh_van_bui_cao", NULL, NULL, NULL, 1.56f,
        2, 4, FACE_DETAIL_ELDER,
        {0.28f, 0.15f, -0.05f, 0.22f, -0.08f, -0.12f, 0.05f, 0.10f, 0.20f, 0.05f, 0.35f},
        {148, 136, 98, 255}, {94, 88, 76, 255}, {98, 95, 66, 255}
    },
    [CAST_BA_LUU] = {
        "female_body", "head_f_elder", "ao_so_nhap_nam", "quan_so_nhap_1",
        "toc_mh_bui_co_trang", NULL, NULL, "non_la_hiep_khach", 1.47f,
        3, 5, FACE_DETAIL_GAUNT,
        {-0.22f, -0.15f, 0.0f, -0.32f, -0.22f, -0.22f, 0.12f, 0.05f, -0.10f, -0.15f, 0.85f},
        {136, 104, 114, 255}, {90, 82, 86, 255}, {105, 70, 76, 255}
    },
    [CAST_ONG_PHAC] = {
        "male_body", "head_m_rugged", "ao_so_nhap_nam", "quan_so_nhap_1",
        "toc_mh_ngan_tu_nhien", NULL, "rau_son_duong", NULL, 1.62f,
        3, 4, FACE_DETAIL_WEATHERED,
        {0.18f, 0.42f, 0.10f, 0.15f, -0.12f, 0.05f, 0.15f, 0.20f, -0.05f, -0.22f, 0.48f},
        {146, 118, 98, 255}, {98, 90, 82, 255}, {107, 86, 73, 255}
    },
    [CAST_HANH] = {
        "female_body", "head_f_village", "ao_so_nhap_nam", "quan_so_nhap_1",
        "toc_mh_hai_bim", NULL, NULL, NULL, 1.62f,
        0, 0, FACE_DETAIL_BLUSH,
        {-0.12f, -0.18f, 0.08f, 0.18f, 0.22f, 0.15f, -0.06f, -0.08f, 0.10f, 0.08f, 0.0f},
        {182, 134, 148, 255}, {96, 92, 104, 255}, {100, 79, 90, 255}
    },
    [CAST_DUC] = {
        "male_body", "head_m_rugged", "ao_so_nhap_nam", "quan_so_nhap_1",
        "toc_mh_duoi_ngua", NULL, "rau_tam_chom", NULL, 1.79f,
        4, 0, FACE_DETAIL_WEATHERED,
        {0.38f, 0.60f, 0.08f, 0.25f, -0.10f, 0.05f, 0.12f, 0.25f, 0.10f, -0.20f, 0.15f},
        {142, 128, 102, 255}, {92, 86, 78, 255}, {97, 86, 65, 255}
    },
    [CAST_COI] = {
        "male_body", "head_m_scholar", "ao_so_nhap_nam", "quan_so_nhap_1",
        "toc_mh_ngan_thu_sinh", NULL, NULL, NULL, 1.61f,
        1, 1, FACE_DETAIL_NONE,
        {-0.35f, -0.32f, 0.05f, -0.05f, 0.20f, 0.10f, -0.05f, -0.10f, 0.18f, 0.12f, 0.0f},
        {126, 152, 118, 255}, {90, 96, 92, 255}, {95, 103, 81, 255}
    },
    [CAST_TU] = {
        "male_body", "head_m_wanderer", "ao_so_nhap_nam", "quan_so_nhap_1",
        "toc_mh_lang_tu", NULL, "rau_kiem_khach", NULL, 1.64f,
        2, 2, FACE_DETAIL_NONE,
        {0.18f, 0.10f, -0.05f, 0.15f, 0.20f, 0.05f, -0.05f, 0.08f, 0.28f, 0.08f, 0.05f},
        {178, 146, 104, 255}, {98, 90, 80, 255}, {126, 104, 72, 255}
    },
    [CAST_TI] = {
        "male_body", "head_m_youth", "ao_so_nhap_nam", "quan_so_nhap_1",
        "toc_mh_ngan_thu_sinh", NULL, NULL, NULL, 1.18f,
        1, 0, FACE_DETAIL_BLUSH,
        {0.28f, -0.18f, -0.32f, 0.18f, 0.55f, 0.05f, -0.32f, -0.12f, 0.20f, 0.18f, -0.20f},
        {196, 142, 98, 255}, {108, 92, 78, 255}, {146, 103, 65, 255}
    },
};

typedef struct {
    ModularInstance figure;
    bool ready;
    uint64_t pipelineEpoch;
} CastMember;

typedef enum {
    CUE_DRUM, CUE_KNOCK, CUE_STEP, CUE_LAUGH, CUE_RIVER, CUE_COUNT
} Cue;

typedef struct {
    bool active;
    bool saveFailed;
    bool interactRequested;
    bool sceneSkipRequested;
    char savePath[768];
    char objectiveText[128];
    int beat;
    int step;
    int health;
    int trainingFinishes;
    int rootHits;
    unsigned harvestMask;
    const StoryBeat *beats[BEAT_COUNT];
    const SceneDef *scene;
    BaiDauRootPhase rootPhase;
    Vector3 rootPosition;
    float phaseClock;
    float stepClock;
    float sceneClock;
    float footDistance;
    float guideDistance;
    float lifeClock;
    bool heldGuard;
    bool glancingPunch;
    Vector3 player;
    Vector3 companion;
    Vector3 cameraPosition;
    Camera3D camera;
    Camera3D openWorldCamera;
    bool hasOpenWorldCamera;
    float characterFrameDt;
    bool hasCamera;
} EpisodeState;

static EpisodeState s;
static bool s_ch1JustCompleted = false;
static char s_subSpeakerBuf[64];
static char s_subLineBuf[512];
static char s_subTitleBuf[192];
static char s_subObjBuf[256];

// Modular render caches belong to the instance address. Keep assets separate
// so the story reset after the intro never moves an instance or loses a sound.
static struct {
    CastMember cast[CAST_COUNT];
    Model models[ASSET_COUNT]; // borrowed from ResourceManager
    Sound cue[CUE_COUNT];
    bool worldReady;
    bool audioReady;
} s_assets;

static const Color s_earth = { 75, 49, 37, 255 };
static const Color s_skin = { 182, 140, 108, 255 };
static const Color s_bamboo = { 159, 146, 91, 255 };
static const Color s_leaf = { 87, 132, 76, 255 };
static const Color s_mint = { 150, 222, 173, 255 };
static const Color s_maskWood = { 155, 107, 69, 255 };

static Vector3 Away(BaiDauAnchor anchor, float x, float y, float z)
{
    return Vector3Add(BaiDau_GetAnchor(anchor), (Vector3){ x, y, z });
}

static float PlanarDistance(Vector3 a, Vector3 b)
{
    return Vector2Distance((Vector2){ a.x, a.z }, (Vector2){ b.x, b.z });
}

static Vector3 Grounded(Vector3 p)
{
    BaiDau_ClampPlayer(&p);
    float ground = MapManager_GetGroundHeightAt(p.x, p.z);
    MapManager_ResolveCollision(&p, 0.22f, 0.18f, &ground);
    p.y = ground;
    return p;
}

static bool Finished(EpisodeBeat beat)
{
    return s.beats[beat] && StoryNovel_IsBeatCompleted(s.beats[beat]->index);
}

static bool HasTechnique(void)
{
    return Finished(BEAT_LESSON) && strcmp(s.beats[BEAT_LESSON]->grantSkill, "THO_THIEN_CONG_PHU") == 0;
}

static bool HasCompanion(void)
{
    return (Finished(BEAT_NAME) || (s.beat == BEAT_NAME && s.step == 1)) &&
           strcmp(s.beats[BEAT_NAME]->companionId, "tieu_linh") == 0;
}

static void ApplyLighting(void)
{
    StoryTimeOfDay time = s.beat < BEAT_COUNT ? s.beats[s.beat]->timeOfDay : STORY_TIME_DAWN;
    BaiDau_SetStoryLighting(time == STORY_TIME_ANY ? 1 : (int)time - (int)STORY_TIME_DAWN);
}

static void SaveCheckpoint(void)
{
    if (!s.savePath[0]) return;
    char temp[sizeof(s.savePath) + 32];
    snprintf(temp, sizeof(temp), "%s.%ld.tmp", s.savePath, (long)BAI_DAU_PROCESS_ID());
    s.saveFailed = !StoryNovel_SaveProgress(temp) || rename(temp, s.savePath) != 0;
    if (s.saveFailed) {
        remove(temp);
        TraceLog(LOG_WARNING, "BAI_DAU: couldn't save chapter checkpoint to %s", s.savePath);
    }
}

static void CompleteBeat(void)
{
    if (s.beat >= BEAT_COUNT) return;
    int completedBeat = s.beat;
    if (!StoryNovel_CompleteBeat(s.beats[s.beat]->index)) {
        TraceLog(LOG_ERROR, "BAI_DAU: missing prerequisite for %s", s.beats[s.beat]->id);
        return;
    }
    // Sync earned Bãi Dâu rewards into PlayerProfile (idempotent via story flags 32/33)
    if (completedBeat == BEAT_LESSON && !PlayerProfile_HasStoryFlag(32)) {
        PlayerProfile_SetStoryFlag(32); // THO_THIEN_CONG_PHU mastered
        PlayerProfile_MarkDirty();
    } else if (completedBeat == BEAT_RIVER && !PlayerProfile_HasStoryFlag(33)) {
        PlayerProfile_SetStoryFlag(33); // Bà Chín's 20 đồng lá gai wage paid
        PlayerProfile *prof = PlayerProfile_GetGlobal();
        if (prof) prof->gold += 20;
        PlayerProfile_MarkDirty();
    } else if (completedBeat == BEAT_H7_THUY_BA &&
               !PlayerProfile_HasStoryFlag(NHQ_STORY_FLAG_QI_AWAKENED)) {
        PlayerProfile_SetStoryFlag(NHQ_STORY_FLAG_QI_AWAKENED);
        PlayerProfile_MarkDirty();
    } else if (completedBeat == BEAT_H11_HOA_DIEM &&
               !PlayerProfile_HasStoryFlag(NHQ_STORY_FLAG_MASTERED)) {
        PlayerProfile_SetStoryFlag(NHQ_STORY_FLAG_QI_AWAKENED);
        PlayerProfile_SetStoryFlag(NHQ_STORY_FLAG_MASTERED);
        PlayerProfile_MarkDirty();
    } else if (completedBeat == BEAT_H14_CO_LOA_LEAD &&
               !PlayerProfile_HasStoryFlag(PLAYER_STORY_FLAG_CH1_COMPLETED)) {
        PlayerProfile_SetStoryFlag(PLAYER_STORY_FLAG_CH1_COMPLETED);
        PlayerProfile_SaveGlobal();
        s_ch1JustCompleted = true;
    }
    s.beat++;
    s.trainingFinishes = 0;
    s.step = 0;
    s.stepClock = 0;
    s.guideDistance = 0;
    SaveCheckpoint();
    ApplyLighting();
}

static void SetStep(int step)
{
    s.step = step;
    s.stepClock = 0;
    s.guideDistance = 0;
}

static int s_lastSpokenCaption = -1;

static int ActiveCaptionIndex(void)
{
    if (!s.scene) return -1;
    int idx = -1;
    for (int i = 0; i < (int)(sizeof(s.scene->captions) / sizeof(s.scene->captions[0])); ++i) {
        const Caption *line = &s.scene->captions[i];
        if (line->line && s.sceneClock >= line->start) idx = i;
    }
    return idx;
}

static void StartScene(EpisodeScene scene)
{
    s.scene = &s_scenes[scene - 1];
    s.sceneClock = 0;
    s_lastSpokenCaption = -1;
    Voice_Stop();
}

static void FinishScene(void)
{
    EpisodeScene kind = s.scene->kind;
    s.scene = NULL;
    s_lastSpokenCaption = -1;
    Voice_Stop();
    switch (kind) {
        case SCENE_CARVER:
        case SCENE_TI:
        case SCENE_NAME:
        case SCENE_OINTMENT:
        case SCENE_DINNER:
        case SCENE_YARD:
            SetStep(1);
            break;
        case SCENE_RIVER:
        case SCENE_MIRROR:
            SetStep(2);
            break;
        case SCENE_H5_FAREWELL:
            CompleteBeat();
            // Journey over Lam Sơn lộ: arrive at Cầu Gỗ outside Lam Kinh for Episode 6!
            s.player = Grounded(BaiDau_GetAnchor(LAM_KINH_WOOD_BRIDGE));
            s.companion = s.player;
            break;
        case SCENE_H14_CO_LOA_LEAD:
            CompleteBeat();
            // Leave Lam Kinh over Cầu Gỗ on the road toward Cổ Loa!
            s.player = Grounded(BaiDau_GetAnchor(LAM_KINH_WOOD_BRIDGE));
            s.companion = s.player;
            break;
        default:
            CompleteBeat();
            break;
    }
}

static void LoadAudio(void)
{
    if (s_assets.audioReady || !IsAudioDeviceReady()) return;
    enum { SAMPLE_RATE = 22050, MAX_SAMPLES = SAMPLE_RATE * 2 };
    static short samples[MAX_SAMPLES];
    static const float duration[CUE_COUNT] = { 1.30f, 0.17f, 0.14f, 0.65f, 2.00f };
    for (int cue = 0; cue < CUE_COUNT; ++cue) {
        unsigned frames = (unsigned)(SAMPLE_RATE * duration[cue]);
        unsigned noiseState = (unsigned)(cue + 1) * 8317u;
        float smoothedNoise = 0;
        for (unsigned frame = 0; frame < frames; ++frame) {
            float t = (float)frame / SAMPLE_RATE;
            noiseState = noiseState * 1664525u + 1013904223u;
            float noise = (float)(noiseState >> 16) / 32768.0f - 1.0f;
            smoothedNoise = Lerp(smoothedNoise, noise, 0.23f);
            float sample;
            switch (cue) {
                case CUE_DRUM:
                    sample = (sinf(6.283185f * 49.0f * t) + 0.25f * sinf(6.283185f * 91.0f * t)) *
                             expf(-5.0f * t) * 0.46f + noise * expf(-54.0f * t) * 0.13f;
                    break;
                case CUE_KNOCK:
                    sample = (sinf(6.283185f * 260.0f * t) + 0.40f * noise) * expf(-57.0f * t) * 0.27f;
                    break;
                case CUE_STEP:
                    sample = (0.5f * sinf(6.283185f * 83.0f * t) + smoothedNoise) * expf(-34.0f * t) * 0.18f;
                    break;
                case CUE_LAUGH: {
                    float syllable = fmodf(t, 0.16f) / 0.16f;
                    float pitch = 550.0f + 70.0f * sinf(t * 13.0f);
                    sample = sinf(6.283185f * t * pitch) * sinf(3.14159f * syllable) *
                             (1.0f - t / duration[cue]) * 0.11f;
                    break;
                }
                default: {
                    float tide = 0.56f + 0.22f * sinf(t * 6.283185f);
                    float seam = Clamp(fminf(t, duration[cue] - t) * 7.0f, 0.0f, 1.0f);
                    sample = smoothedNoise * tide * seam * 0.43f;
                    break;
                }
            }
            samples[frame] = (short)(Clamp(sample, -1.0f, 1.0f) * 32000.0f);
        }
        Wave wave = {
            .frameCount = frames, .sampleRate = SAMPLE_RATE,
            .sampleSize = 16, .channels = 1, .data = samples,
        };
        s_assets.cue[cue] = LoadSoundFromWave(wave);
    }
    s_assets.audioReady = true;
}

static void PlayCue(Cue cue)
{
    if (s_assets.audioReady && s_assets.cue[cue].frameCount > 0) PlaySound(s_assets.cue[cue]);
}

static size_t CountSceneCues(EpisodeScene scene, Cue *cue, const float **schedule)
{
    static const float drum[] = { 0.20f, 1.30f, 2.40f, 3.50f };
    static const float knock[] = { 1.00f, 1.38f, 1.76f };
    static const float laugh[] = { 2.5f };
    static const float yardDrum[] = { 7.12f };
    switch (scene) {
        case SCENE_NIGHT:
            *cue = CUE_DRUM;
            *schedule = drum;
            return sizeof(drum) / sizeof(drum[0]);
        case SCENE_MASK:
            *cue = CUE_KNOCK;
            *schedule = knock;
            return sizeof(knock) / sizeof(knock[0]);
        case SCENE_GUAVA:
            *cue = CUE_LAUGH;
            *schedule = laugh;
            return sizeof(laugh) / sizeof(laugh[0]);
        case SCENE_YARD:
            *cue = CUE_DRUM;
            *schedule = yardDrum;
            return sizeof(yardDrum) / sizeof(yardDrum[0]);
        default:
            return 0;
    }
}

static void UpdateScene(float dt, bool skip)
{
    if (skip) {
        FinishScene();
        return;
    }
    float previous = s.sceneClock;
    s.sceneClock += dt;
    Cue cue;
    const float *schedule;
    size_t count = CountSceneCues(s.scene->kind, &cue, &schedule);
    for (size_t i = 0; i < count; ++i) {
        if (previous < schedule[i] && s.sceneClock >= schedule[i]) PlayCue(cue);
    }
    if (s.scene->kind == SCENE_NIGHT && previous < 18.5f && s.sceneClock >= 18.5f) {
        PlayCue(CUE_LAUGH);
    }
    const int capIdx = ActiveCaptionIndex();
    if (capIdx >= 0 && capIdx != s_lastSpokenCaption && s.scene) {
        s_lastSpokenCaption = capIdx;
        const Caption *cap = &s.scene->captions[capIdx];
        char lineKey[64];
        snprintf(lineKey, sizeof(lineKey), "%s_%d", s_sceneIds[s.scene->kind], capIdx);
        const char *speaker = cap->speaker;
        const char *text = StoryLoc_GetLine(lineKey, &speaker, cap->speaker, cap->line);
        Voice_Speak(lineKey, speaker, text, StoryLoc_GetLanguage());
    }
    if (s.sceneClock >= s.scene->duration) FinishScene();
}

static Vector3 CurrentGoal(void)
{
    switch (s.beat) {
        case BEAT_CAKE:
        case BEAT_MESSAGE: return BaiDau_GetAnchor(BAI_DAU_CAKE);
        case BEAT_MEET: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_DINH : BAI_DAU_TRAINING);
        case BEAT_LESSON: return BaiDau_GetAnchor(BAI_DAU_TRAINING);
        case BEAT_CARVER: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_WORKSHOP_PORCH : BAI_DAU_CAKE);
        case BEAT_GUAVA: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_STREAM : BAI_DAU_GUAVA);
        case BEAT_NAME: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_GUAVA : BAI_DAU_FLUTE);
        case BEAT_ROOT:
            if (s.step == 2) return s.rootPosition;
            if (s.step == 0) {
                Vector3 best = s.player;
                float distance = INFINITY;
                for (int i = 0; i < 3; ++i) {
                    if (s.harvestMask & (1u << i)) continue;
                    Vector3 patch = BaiDau_GetAnchor((BaiDauAnchor)(BAI_DAU_GAI_1 + i));
                    float candidate = PlanarDistance(s.player, patch);
                    if (candidate < distance) {
                        best = patch;
                        distance = candidate;
                    }
                }
                return best;
            }
            return BaiDau_GetAnchor(BAI_DAU_ENCOUNTER);
        case BEAT_RIVER:
            return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_DINH :
                                    s.step == 1 ? BAI_DAU_RIVER : BAI_DAU_CAKE);
        case BEAT_MASK:
            return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_HOME_DOOR :
                                    s.step == 1 ? BAI_DAU_WORKSHOP_MIRROR : BAI_DAU_WORKSHOP_MASK);
        case BEAT_NIGHT: return BaiDau_GetAnchor(s.step == 0 ? BAI_DAU_HOME_YARD : BAI_DAU_HOME_WINDOW);
        case BEAT_H2_DAWN: return BaiDau_GetAnchor(BAI_DAU_WORKSHOP_PORCH);
        case BEAT_H2_FESTIVAL: return BaiDau_GetAnchor(BAI_DAU_FESTIVAL_STAGE);
        case BEAT_H2_OLD_FERRY: return BaiDau_GetAnchor(BAI_DAU_OLD_FERRY);
        case BEAT_H2_NIGHT_FERRY: return BaiDau_GetAnchor(BAI_DAU_OLD_FERRY);
        case BEAT_H3_OAR_PREP: return BaiDau_GetAnchor(BAI_DAU_OLD_FERRY);
        case BEAT_H3_CROSSING: return BaiDau_GetAnchor(BAI_DAU_OLD_FERRY);
        case BEAT_H3_DAWN_MASK: return BaiDau_GetAnchor(BAI_DAU_WORKSHOP_PORCH);
        case BEAT_H4_ONG_DO: return BaiDau_GetAnchor(BAI_DAU_RIVER);
        case BEAT_H4_RESCUE: return BaiDau_GetAnchor(BAI_DAU_OLD_FERRY);
        case BEAT_H5_TROUGH: return BaiDau_GetAnchor(BAI_DAU_DRAGON_EYE_STREAM);
        case BEAT_H5_HOLLOWS: return BaiDau_GetAnchor(BAI_DAU_DRAGON_EYE_HOLLOWS);
        case BEAT_H5_FAREWELL: return BaiDau_GetAnchor(BAI_DAU_DINH);
        case BEAT_H6_ARRIVAL: return BaiDau_GetAnchor(LAM_KINH_OUTER_MARKET);
        case BEAT_H6_PALACE: return BaiDau_GetAnchor(LAM_KINH_PALACE);
        case BEAT_H6_DUONG_TUC: return BaiDau_GetAnchor(LAM_KINH_TIMBER_YARD);
        case BEAT_H6_ANCIENT_WELL: return BaiDau_GetAnchor(LAM_KINH_ANCIENT_WELL);
        case BEAT_H7_PARCEL: return BaiDau_GetAnchor(LAM_KINH_ANTIQUE_SHOP);
        case BEAT_H7_THUY_BA: return BaiDau_GetAnchor(LAM_KINH_TIMBER_YARD);
        case BEAT_H8_KIM_PHONG: return BaiDau_GetAnchor(LAM_KINH_MUSIC_SHOP);
        case BEAT_H9_MACH_NUOC: return BaiDau_GetAnchor(LAM_KINH_OLD_GARDEN);
        case BEAT_H10_ONG_HOE: return BaiDau_GetAnchor(LAM_KINH_HOE_HOUSE);
        case BEAT_H11_HOA_DIEM: return BaiDau_GetAnchor(LAM_KINH_FESTIVAL_YARD);
        case BEAT_H12_MOC_AM: return BaiDau_GetAnchor(LAM_KINH_FESTIVAL_YARD);
        case BEAT_H13_TRA_LUOI: return BaiDau_GetAnchor(LAM_KINH_KAPOK_FERRY);
        case BEAT_H13_BAY_GAO: return BaiDau_GetAnchor(LAM_KINH_TIMBER_YARD);
        case BEAT_H14_THANH_SAT: return BaiDau_GetAnchor(LAM_KINH_HEN_HOUSE);
        case BEAT_H14_LO_REN: return BaiDau_GetAnchor(LAM_KINH_SMITHY);
        case BEAT_H14_XOM_NHUOM: return BaiDau_GetAnchor(LAM_KINH_INDIGO_LANE);
        case BEAT_H14_CO_LOA_LEAD: return BaiDau_GetAnchor(LAM_KINH_CARGO_WHARF);
        default: return s.player;
    }
}

static const char *CurrentPrompt(void)
{
    switch (s.beat) {
        case BEAT_CAKE: return "[F] Buộc củi ở lò bánh Bà Chín";
        case BEAT_MESSAGE: return "[F] Nhận việc hái lá và nghe Đực nhắn";
        case BEAT_MEET: return s.step == 0 ? "[F] Chào ông Từ" : "[1] Đốn Củi Quyền ở sân đình";
        case BEAT_LESSON:
            if (s.step == 0) return "Giữ [6] hoặc [F] · Thủ Tấn Bãi Dâu";
            if (s.step == 1) return s.stepClock < 0.68f ?
                                    "Đợi nhịp cành tre" : "[6] hoặc [F] · Gạt cành tre (Thủ Tấn)";
            return "[2] Đẩy Mái Chèo Chưởng · [3] Đá Gốc Dâu Cước · [5] Liên Hoàn";
        case BEAT_CARVER: return s.step == 0 ? "[F] Nói chuyện với ông Phác" : "[F] Lấy giỏ hái lá ở lò bánh";
        case BEAT_GUAVA: return s.step == 0 ? "[F] Hỏi chuyện Tí bên suối cạn" : "[F] Gãi nhẹ vào gốc cây ổi";
        case BEAT_NAME: return s.step == 0 ? "[F] Đặt tên Tiểu Linh" : "[F] Nhặt chiếc sáo của Tí";
        case BEAT_ROOT:
            if (s.step == 0) return "[F] Hái lá gai";
            if (s.step == 1) return "[F] Xuống lối mòn";
            if (!s.health) return "[F] Nghỉ và thử lại";
            if (s.rootPhase == BAI_DAU_ROOT_WINDUP) return "F · Gạt cú quét";
            if (s.rootPhase == BAI_DAU_ROOT_OPEN) return "X  Xung chưởng   C  Đạp thấp";
            if (s.glancingPunch) return "Lớp rễ quá cứng. Chờ nó ra đòn rồi gạt.";
            return "Giữ khoảng cách và quan sát sinh vật";
        case BEAT_RIVER:
            return s.step == 0 ? "[F] Báo ông Từ về sinh vật rễ cây" :
                   s.step == 1 ? "[F] Lắng nghe bên bến sông" : "[F] Giao lá gai cho Bà Chín";
        case BEAT_MASK:
            return s.step == 0 ? "[F] Về nhà và nghe Hạnh báo tin" :
                   s.step == 1 ? "[F] Nhìn vào gương đồng" : "[F] Soi đèn vào chiếc mặt nạ thứ sáu";
        case BEAT_NIGHT: return s.step == 0 ? "Z  Luyện quyền ngoài sân" : "[F] Nhìn qua khe liếp";
        case BEAT_H2_DAWN: return "[F] Kiểm tra xưởng mộc sáng hôm sau";
        case BEAT_H2_FESTIVAL: return "[F] Gặp A Mây ở sân hội Xuân Phả";
        case BEAT_H2_OLD_FERRY:
            return s.step == 0 ? "Khinh Công qua bãi bùn: Space (Nhảy) + Shift (Lướt)"
                               : "[F] Gặp lão Sầm & tìm thẻ gỗ ở Bến Đò Cũ";
        case BEAT_H2_NIGHT_FERRY: return "[F] Lần theo sợi chỉ đỏ ra Bến Đò Cũ";
        case BEAT_H3_OAR_PREP:
            return s.step == 0 ? "Thô Thiển Công Phu: [2] Đẩy Mái Chèo Chưởng (x2) thử sức mái chèo"
                               : "[F] Mượn mái chèo cũ của lão Sầm";
        case BEAT_H3_CROSSING: return "[F] Lên chuyến đò sang bờ ký ức";
        case BEAT_H3_DAWN_MASK: return "[F] Soi chiếc mặt nạ thứ sáu lúc rạng sáng";
        case BEAT_H4_ONG_DO: return "[F] Đưa mái chèo cũ cho bà Lựu & lão Sầm";
        case BEAT_H4_RESCUE:
            return s.step == 0 ? "Phá Rễ Đen cứu ông Phác: [1/2/3/4/5] (3 đòn Thô Thiển Công Phu)"
                               : "[F] Lên chuyến đò cuối của ông Độ cứu ông Phác";
        case BEAT_H5_TROUGH:
            return s.step == 0 ? "Khinh Công Núi Mắt Rồng: Space x2 (Nhảy Đôi) + Giữ Space (Lướt Gió) / [4] Phong Trần Bộ"
                               : "[F] Kiểm tra máng nước tre trên khe núi";
        case BEAT_H5_HOLLOWS: return "[F] Khám phá Hai Hốc Mắt Rồng & Am Đá";
        case BEAT_H5_FAREWELL: return "[F] Nhận thư giới thiệu đến Lam Kinh từ ông Từ";
        case BEAT_H6_ARRIVAL: return "[F] Trao thư cho bác Ninh ở Chợ Ngoài Lam Kinh";
        case BEAT_H6_PALACE: return "[F] Gặp Liên tại Chính Điện Lam Kinh";
        case BEAT_H6_DUONG_TUC:
            if (s.step == 0) return "Luyện Liên Hoàn Thô Thiển: [1] + [2] + [3] hoặc [5] Liên Hoàn Thô Quyền";
            if (s.step == 1) return "Giữ [7] hoặc [F] · Dưỡng Tức Khinh Thân (1.2s) lắng nghe Mộc Âm";
            return "[F] Nghe bà Sương giảng giải Mộc Âm";
        case BEAT_H6_ANCIENT_WELL: return "[F] Ra Giếng Cổ Lam Kinh nghe năm nhịp gõ";
        case BEAT_H7_PARCEL: return "[F] Mở gói vải của bác Ninh & dò đường nước";
        case BEAT_H7_THUY_BA:
            return s.step == 0 ? "[2] Luyện Thủy Ba Chưởng với bà Sương"
                               : "[F] Hoàn tất Thủy Ba Chưởng & Dưỡng Khí";
        case BEAT_H8_KIM_PHONG:
            return s.step == 0 ? "[1] Thử lực gõ gỗ & Kim Phong Quyền"
                               : "[F] Kiểm tra cái mõ cũ cùng bác Thuyên & Duy";
        case BEAT_H9_MACH_NUOC:
            return s.step == 0 ? "[3] Dậm Thổ Chấn Cước khơi đường nước"
                               : "[F] Nghe Cẩn kể chuyện gói vải ở giếng";
        case BEAT_H10_ONG_HOE: return "[F] Gặp ông Hòe sau dãy sào vải chàm";
        case BEAT_H11_HOA_DIEM:
            return s.step == 0 ? "[5] Thu nhịp Hỏa Diễm Quyền trước sân hội"
                               : "[F] Tìm Mận & kiểm tra vòng gỗ ba chốt";
        case BEAT_H12_MOC_AM: return "[F] Tháo vòng gỗ giúp Mộc Âm nghe tiếng mình";
        case BEAT_H13_TRA_LUOI: return "[F] Cùng ông Bường & bà Hến trả lưới bên cây gạo";
        case BEAT_H13_BAY_GAO:
            return s.step == 0 ? "Giữ [6] hoặc [F] · Thủ thế bài thử bảy gáo"
                               : "[F] Soi bản in ngược & nhận lời nhờ của ông Bường";
        case BEAT_H14_THANH_SAT: return "[F] Diễn kín cho bà Hến làm thanh sắt ăn mía";
        case BEAT_H14_LO_REN: return "[F] Nhờ bác Dần khâu lại đệm tập ở lò rèn";
        case BEAT_H14_XOM_NHUOM:
            return s.step == 0 ? "[3] Dậm Thổ Chấn Cước chặn xe chở vải chàm"
                               : "[F] Nghe Sim hát & nhận bộ Lam Sơn Bố Y";
        case BEAT_H14_CO_LOA_LEAD: return "[F] Nhận đầu mối thợ đúc Cổ Loa từ Cẩn & rời Lam Kinh";
        default: return NULL;
    }
}

static void MovePlayer(Vector2 input, bool sprint, bool guard, float dt)
{
    if (Vector2LengthSqr(input) <= 0.0001f) return;
    if (Vector2LengthSqr(input) > 1.0f) input = Vector2Normalize(input);
    float speed = sprint ? 7.0f : 4.6f;
    if (s.beat == BEAT_ROOT && s.step == 2) speed = sprint ? 5.0f : 3.8f;
    if (guard) speed *= 0.55f;
    Vector3 next = s.player;
    next.x += input.x * speed * dt;
    next.z += input.y * speed * dt;
    next = Grounded(next);
    float travel = PlanarDistance(s.player, next);
    s.footDistance += travel;
    if (s.footDistance >= 1.35f) {
        PlayCue(CUE_STEP);
        s.footDistance = 0;
    }
    s.player = next;
}

static void ResetEncounter(void)
{
    s.rootPosition = BaiDau_GetAnchor(BAI_DAU_ENCOUNTER);
    s.health = 3;
    s.rootHits = 0;
    s.rootPhase = BAI_DAU_ROOT_APPROACH;
    s.phaseClock = 0;
    s.glancingPunch = false;
}

static void UpdateFight(BaiDauEpisodeInput input, float dt)
{
    if (!s.health) {
        if (input.interact) {
            s.player = Grounded(Away(BAI_DAU_ENCOUNTER, 2.0f, 0, 2.0f));
            ResetEncounter();
            SetStep(1);
        }
        return;
    }
    if (PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_ENCOUNTER)) > 11.0f) {
        ResetEncounter();
        SetStep(1);
        return;
    }
    float distance = PlanarDistance(s.player, s.rootPosition);
    s.phaseClock += dt;
    if (s.rootPhase == BAI_DAU_ROOT_APPROACH) {
        if (distance > 1.45f) {
            Vector3 step = Vector3Scale(Vector3Subtract(s.player, s.rootPosition),
                                        fminf(dt * 2.55f, distance - 1.45f) / distance);
            s.rootPosition = Grounded(Vector3Add(s.rootPosition, step));
        } else {
            s.rootPhase = BAI_DAU_ROOT_WINDUP;
            s.phaseClock = 0;
        }
        if (input.punch && distance <= 2.2f) {
            s.glancingPunch = true;
            PlayCue(CUE_KNOCK);
        }
    } else if (s.rootPhase == BAI_DAU_ROOT_WINDUP) {
        if (s.phaseClock >= 0.84f) {
            if (distance <= 1.98f && !input.guard) s.health--;
            PlayCue(CUE_KNOCK);
            s.rootPhase = BAI_DAU_ROOT_OPEN;
            s.phaseClock = 0;
        }
    } else if (s.phaseClock >= 1.13f || ((input.palm || input.kick) && distance <= 2.1f)) {
        if (s.phaseClock < 1.13f) {
            s.rootHits++;
            PlayCue(CUE_KNOCK);
            if (s.rootHits == 3) {
                SetStep(3);
                StartScene(SCENE_SPROUT);
                return;
            }
        }
        s.rootPhase = BAI_DAU_ROOT_APPROACH;
        s.phaseClock = 0;
    }
}

static void UpdateObjective(BaiDauEpisodeInput input, float dt)
{
    float distance = PlanarDistance(s.player, CurrentGoal());
    bool interact = input.interact && distance <= 2.30f;
    bool close = distance <= 2.8f;
    switch (s.beat) {
        case BEAT_CAKE:
            if (interact) StartScene(SCENE_CAKE);
            break;
        case BEAT_MESSAGE:
            if (interact) StartScene(SCENE_MESSAGE);
            break;
        case BEAT_MEET:
            if (s.step == 0 && interact) SetStep(1);
            else if (s.step == 1 && close && input.punch) StartScene(SCENE_SPAR);
            break;
        case BEAT_LESSON:
            if (!close) { s.stepClock = 0; break; }
            if (s.step == 0) {
                s.stepClock = input.guard ? s.stepClock + dt : 0;
                if (s.stepClock >= 1.15f) SetStep(1);
            } else if (s.step == 1) {
                s.stepClock += dt;
                if (s.stepClock > 1.38f) s.stepClock = 0;
                if (s.stepClock >= 0.68f && input.guard && !s.heldGuard) {
                    PlayCue(CUE_KNOCK);
                    SetStep(2);
                }
            } else {
                if (input.palm) s.trainingFinishes |= 1;
                if (input.kick) s.trainingFinishes |= 2;
                if (input.palm || input.kick) PlayCue(CUE_KNOCK);
                if (s.trainingFinishes == 3) CompleteBeat();
            }
            break;
        case BEAT_CARVER:
            if (s.step == 0 && interact) StartScene(SCENE_CARVER);
            else if (s.step == 1 && interact) CompleteBeat();
            break;
        case BEAT_GUAVA:
            if (interact) StartScene(s.step == 0 ? SCENE_TI : SCENE_GUAVA);
            break;
        case BEAT_NAME:
            if (s.step == 0 && interact) StartScene(SCENE_NAME);
            else if (s.step == 1 && interact) CompleteBeat();
            break;
        case BEAT_ROOT:
            if (s.step == 0 && interact) {
                Vector3 goal = CurrentGoal();
                for (int i = 0; i < 3; ++i) {
                    Vector3 patch = BaiDau_GetAnchor((BaiDauAnchor)(BAI_DAU_GAI_1 + i));
                    if (!(s.harvestMask & (1u << i)) && PlanarDistance(goal, patch) < 0.05f) {
                        s.harvestMask |= 1u << i;
                        break;
                    }
                }
                if (s.harvestMask == 7u) SetStep(1);
            } else if (s.step == 1 && interact) {
                ResetEncounter();
                SetStep(2);
            } else if (s.step == 2) {
                UpdateFight(input, dt);
            }
            break;
        case BEAT_RIVER:
            if (interact) StartScene(s.step == 0 ? SCENE_OINTMENT : s.step == 1 ? SCENE_RIVER : SCENE_PAY);
            break;
        case BEAT_MASK:
            if (interact) StartScene(s.step == 0 ? SCENE_DINNER : s.step == 1 ? SCENE_MIRROR : SCENE_MASK);
            break;
        case BEAT_NIGHT:
            if (s.step == 0 && close && input.punch) StartScene(SCENE_YARD);
            else if (s.step == 1 && interact) StartScene(SCENE_NIGHT);
            break;
        case BEAT_H2_DAWN: if (interact) StartScene(SCENE_H2_DAWN); break;
        case BEAT_H2_FESTIVAL: if (interact) StartScene(SCENE_H2_FESTIVAL); break;
        case BEAT_H2_OLD_FERRY:
            if (s.step == 0) {
                if (input.jump || input.airJump) s.trainingFinishes |= 1;
                if (input.dash || input.glide) s.trainingFinishes |= 2;
                if (s.trainingFinishes == 3) {
                    PlayCue(CUE_KNOCK);
                    SetStep(1);
                }
            } else if (interact) {
                StartScene(SCENE_H2_OLD_FERRY);
            }
            break;
        case BEAT_H2_NIGHT_FERRY: if (interact) StartScene(SCENE_H2_NIGHT_FERRY); break;
        case BEAT_H3_OAR_PREP:
            if (s.step == 0) {
                if ((close || PlanarDistance(s.player, CurrentGoal()) <= 14.0f) && (input.palm || input.finisher)) {
                    s.trainingFinishes++;
                    PlayCue(CUE_KNOCK);
                    if (s.trainingFinishes >= 2) SetStep(1);
                }
            } else if (interact) {
                StartScene(SCENE_H3_OAR_PREP);
            }
            break;
        case BEAT_H3_CROSSING: if (interact) StartScene(SCENE_H3_CROSSING); break;
        case BEAT_H3_DAWN_MASK: if (interact) StartScene(SCENE_H3_DAWN_MASK); break;
        case BEAT_H4_ONG_DO: if (interact) StartScene(SCENE_H4_ONG_DO); break;
        case BEAT_H4_RESCUE:
            if (s.step == 0) {
                if (PlanarDistance(s.player, CurrentGoal()) <= 16.0f &&
                    (input.punch || input.palm || input.kick || input.finisher)) {
                    s.trainingFinishes += input.finisher ? 2 : 1;
                    PlayCue(CUE_KNOCK);
                    if (s.trainingFinishes >= 3) SetStep(1);
                }
            } else if (interact) {
                StartScene(SCENE_H4_RESCUE);
            }
            break;
        case BEAT_H5_TROUGH:
            if (s.step == 0) {
                if (input.airJump || input.glide || input.dash) {
                    PlayCue(CUE_KNOCK);
                    SetStep(1);
                }
            } else if (interact) {
                StartScene(SCENE_H5_TROUGH);
            }
            break;
        case BEAT_H5_HOLLOWS: if (interact) StartScene(SCENE_H5_HOLLOWS); break;
        case BEAT_H5_FAREWELL: if (interact) StartScene(SCENE_H5_FAREWELL); break;
        case BEAT_H6_ARRIVAL: if (interact) StartScene(SCENE_H6_ARRIVAL); break;
        case BEAT_H6_PALACE: if (interact) StartScene(SCENE_H6_PALACE); break;
        case BEAT_H6_DUONG_TUC:
            if (s.step == 0) {
                if (input.punch) s.trainingFinishes |= 1;
                if (input.palm)  s.trainingFinishes |= 2;
                if (input.kick)  s.trainingFinishes |= 4;
                if (input.finisher) s.trainingFinishes = 7;
                if (input.punch || input.palm || input.kick || input.finisher) PlayCue(CUE_KNOCK);
                if (s.trainingFinishes == 7) SetStep(1);
            } else if (s.step == 1) {
                s.stepClock = input.guard ? s.stepClock + dt : 0.0f;
                if (s.stepClock >= 1.2f) {
                    PlayCue(CUE_DRUM);
                    SetStep(2);
                }
            } else if (interact) {
                StartScene(SCENE_H6_DUONG_TUC);
            }
            break;
        case BEAT_H6_ANCIENT_WELL: if (interact) StartScene(SCENE_H6_ANCIENT_WELL); break;
        case BEAT_H7_PARCEL: if (interact) StartScene(SCENE_H7_PARCEL); break;
        case BEAT_H7_THUY_BA:
            if (s.step == 0) { if (input.palm) { PlayCue(CUE_KNOCK); SetStep(1); } }
            else if (interact) StartScene(SCENE_H7_THUY_BA);
            break;
        case BEAT_H8_KIM_PHONG:
            if (s.step == 0) { if (input.punch) { PlayCue(CUE_KNOCK); SetStep(1); } }
            else if (interact) StartScene(SCENE_H8_KIM_PHONG);
            break;
        case BEAT_H9_MACH_NUOC:
            if (s.step == 0) { if (input.kick) { PlayCue(CUE_DRUM); SetStep(1); } }
            else if (interact) StartScene(SCENE_H9_MACH_NUOC);
            break;
        case BEAT_H10_ONG_HOE: if (interact) StartScene(SCENE_H10_ONG_HOE); break;
        case BEAT_H11_HOA_DIEM:
            if (s.step == 0) { if (input.finisher) { PlayCue(CUE_DRUM); SetStep(1); } }
            else if (interact) StartScene(SCENE_H11_HOA_DIEM);
            break;
        case BEAT_H12_MOC_AM: if (interact) StartScene(SCENE_H12_MOC_AM); break;
        case BEAT_H13_TRA_LUOI: if (interact) StartScene(SCENE_H13_TRA_LUOI); break;
        case BEAT_H13_BAY_GAO:
            if (s.step == 0) {
                if (input.guard || input.interact) { PlayCue(CUE_KNOCK); SetStep(1); }
            } else if (interact) StartScene(SCENE_H13_BAY_GAO);
            break;
        case BEAT_H14_THANH_SAT: if (interact) StartScene(SCENE_H14_THANH_SAT); break;
        case BEAT_H14_LO_REN: if (interact) StartScene(SCENE_H14_LO_REN); break;
        case BEAT_H14_XOM_NHUOM:
            if (s.step == 0) { if (input.kick) { PlayCue(CUE_DRUM); SetStep(1); } }
            else if (interact) StartScene(SCENE_H14_XOM_NHUOM);
            break;
        case BEAT_H14_CO_LOA_LEAD: if (interact) StartScene(SCENE_H14_CO_LOA_LEAD); break;
        default:
            break;
    }
}

static int LoadedPart(const char *itemId, ModularSlot slot)
{
    if (!itemId) return -1;
    int index = ModularSystem_FindItem(itemId);
    if (index < 0) {
        const WardrobeCatalogItem *item = Wardrobe_GetCatalogItem(itemId);
        if (!item || item->slot != slot || !FileExists(item->modelPath)) return -1;
        index = ModularSystem_RegisterItem(item->id, item->slot, item->isSkinned,
            item->boneSocket[0] ? item->boneSocket : NULL, item->socketOffsetPos,
            item->socketOffsetRot, item->modelPath);
        if (index < 0) return -1;
        ModularSystem_SetBodyCoverage(index, item->bodyCoverage);
    }
    const ModularItemDef *part = ModularSystem_GetItem(index);
    return part && part->slot == slot && part->loaded && part->model.meshCount > 0 ? index : -1;
}

static bool OpeningVillager(int id)
{
    return id == CAST_BA_CHIN || id == CAST_BA_LUU;
}

void BaiDauEpisode_PrewarmPipelines(uint64_t epoch, ModularPreparedMeshFn visit, void *userData)
{
    if (!visit || !epoch) return;
    for (int i = 0; i < CAST_COUNT; ++i) {
        CastMember *member = &s_assets.cast[i];
        if (!OpeningVillager(i) || !member->ready || member->pipelineEpoch == epoch) continue;
        ModularInstance_Prewarm(&member->figure, visit, userData);
        member->pipelineEpoch = epoch;
    }
}

static void LoadCast(bool prewarm)
{
    if (!CharacterModel_IsLoaded()) return;

    bool privateBuffers = !CharacterModel_IsGpuSkinningEnabled();
    int readyCount = 0;
    for (int i = 0; i < CAST_COUNT; ++i) {
        if (s_assets.cast[i].ready) continue;
        const CastDef *def = &s_castDefs[i];
        ModularLoadout loadout;
        for (int slot = 0; slot < MODULAR_SLOT_COUNT; ++slot) loadout.itemIndices[slot] = -1;
        loadout.itemIndices[MODULAR_SLOT_BASE_BODY] = LoadedPart(def->body, MODULAR_SLOT_BASE_BODY);
        loadout.itemIndices[MODULAR_SLOT_TORSO] = LoadedPart(def->shirt, MODULAR_SLOT_TORSO);
        loadout.itemIndices[MODULAR_SLOT_LEGS] = LoadedPart(def->pants, MODULAR_SLOT_LEGS);
        // The chapter should remain readable if optional wardrobe outfits
        // are missing or installed under the full-outfit slot.
        if (loadout.itemIndices[MODULAR_SLOT_TORSO] < 0)
            loadout.itemIndices[MODULAR_SLOT_TORSO] = LoadedPart("ao_so_nhap_nam", MODULAR_SLOT_TORSO);
        if (loadout.itemIndices[MODULAR_SLOT_LEGS] < 0)
            loadout.itemIndices[MODULAR_SLOT_LEGS] = LoadedPart("quan_so_nhap_1", MODULAR_SLOT_LEGS);
        if (loadout.itemIndices[MODULAR_SLOT_BASE_BODY] < 0 ||
            loadout.itemIndices[MODULAR_SLOT_TORSO] < 0 ||
            loadout.itemIndices[MODULAR_SLOT_LEGS] < 0) {
            continue;
        }
        loadout.itemIndices[MODULAR_SLOT_HEAD] = LoadedPart(def->head, MODULAR_SLOT_HEAD);
        loadout.itemIndices[MODULAR_SLOT_HAIR] = LoadedPart(def->hair, MODULAR_SLOT_HAIR);
        loadout.itemIndices[MODULAR_SLOT_EYEBROWS] = LoadedPart(def->eyebrows, MODULAR_SLOT_EYEBROWS);
        loadout.itemIndices[MODULAR_SLOT_BEARD] = LoadedPart(def->beard, MODULAR_SLOT_BEARD);
        loadout.itemIndices[MODULAR_SLOT_HEADGEAR] = LoadedPart(def->hat, MODULAR_SLOT_HEADGEAR);

        ModularInstance *figure = &s_assets.cast[i].figure;
        ModularInstance_Init(figure, MODULAR_TIER_HERO);
        figure->useUniqueGpuBuffers = privateBuffers;
        if (!ModularInstance_ApplyLoadout(figure, &loadout, 0, false)) continue;
        Appearance_ApplyToInstance(figure, def->skinToneIdx, def->hairColorIdx,
                                   def->faceDetailId, def->morphs, FACE_MORPH_COUNT);
        ModularInstance_SetSlotTint(figure, MODULAR_SLOT_TORSO, def->shirtTint);
        ModularInstance_SetSlotTint(figure, MODULAR_SLOT_LEGS, def->pantsTint);
        s_assets.cast[i].ready = true;
        if (prewarm && OpeningVillager(i)) {
            // First-use face and hair composites read back the diffuse image.
            // Fill the character-owned caches before the first story draw.
            const int body = figure->loadout.itemIndices[MODULAR_SLOT_BASE_BODY];
            const int hair = figure->loadout.itemIndices[MODULAR_SLOT_HAIR];
            const ModularItemDef *base = body >= 0 ? ModularSystem_GetItem(body) : NULL;
            const ModularItemDef *strands = hair >= 0 ? ModularSystem_GetItem(hair) : NULL;
            if (base && base->loaded && figure->faceDetailId != FACE_DETAIL_NONE)
                FaceDetail_GetCompositeTexture(base->id, base->model, figure->faceDetailId);
            if (strands && strands->loaded)
                FaceDetail_GetNeutralHairTexture(strands->model);
            ModularInstance_Prewarm(figure, NULL, NULL);
        }
    }
    if (prewarm) return;
    for (int i = 0; i < CAST_COUNT; ++i) {
        if (!s_assets.cast[i].ready) continue;
        CharacterAnimState *state = &s_assets.cast[i].figure.animState;
        CharacterModel_ResetState(state);
        CharacterModel_UpdateLocomotion(state, (float)i * 0.075f, CHAR_ANIM_IDLE);
        readyCount++;
    }
    TraceLog(LOG_INFO, "BAI_DAU: %d/%d chapter characters use the shared humanoid rig", readyCount, CAST_COUNT);
}

static void LoadWorld(void)
{
    if (s_assets.worldReady) return;
    for (int i = 0; i < ASSET_COUNT; ++i) {
        char path[128];
        snprintf(path, sizeof(path), "assets/models/%s.glb", s_modelPaths[i]);
        if (FileExists(path)) s_assets.models[i] = ResourceManager_LoadModel(path);
    }
    s_assets.worldReady = true;
}

void BaiDauEpisode_PrewarmAssets(void)
{
    if (s.active || !IsWindowReady()) return;
    // Discover platform voices while loading. Direct chapter starts still
    // initialize the voice service in StartEpisode.
    Voice_Init();
    LoadWorld();
    LoadCast(true);
    LoadAudio();
}

static bool StartEpisode(const char *savePath)
{
    if (!StoryNovel_Init(NULL)) return false;
    memset(&s, 0, sizeof(s));
    if (savePath) {
        if (strlen(savePath) >= sizeof(s.savePath)) { StoryNovel_Shutdown(); return false; }
        snprintf(s.savePath, sizeof(s.savePath), "%s", savePath);
        if (FileExists(s.savePath) && !StoryNovel_LoadProgress(s.savePath)) {
            StoryNovel_Shutdown();
            return false;
        }
    }
    for (int i = 0; i < BEAT_COUNT; ++i) {
        const StoryBeat *beat = StoryNovel_FindBeatById(s_beatIds[i]);
        if (!beat || beat->bookNum != 1 || beat->chapterNum != 1 ||
            beat->episodeNum < 1 || beat->episodeNum > 14 ||
            strcmp(beat->mapId, "bai_dau") != 0) {
            TraceLog(LOG_ERROR, "BAI_DAU: missing or invalid quest binding %s", s_beatIds[i]);
            StoryNovel_Shutdown();
            return false;
        }
        s.beats[i] = beat;
    }
    while (s.beat < BEAT_COUNT && Finished((EpisodeBeat)s.beat)) s.beat++;
    s.player = BaiDau_GetAnchor(s.beat < BEAT_COUNT ? s_restartAnchor[s.beat] : BAI_DAU_HOME_YARD);
    s.player.z += 1.5f;
    s.player = Grounded(s.player);
    s.companion = s.player;
    s.health = 3;
    s.active = true;
    StoryLoc_Init(NULL);
    Voice_Init();
    ApplyLighting();
    if (IsWindowReady()) {
        LoadWorld();
        LoadCast(false);
        LoadAudio();
    }
    return true;
}

static void ReleaseEpisodeAssets(void)
{
    for (int i = 0; i < CAST_COUNT; ++i) {
        if (s_assets.cast[i].ready) ModularInstance_ReleaseRenderCache(&s_assets.cast[i].figure);
    }
    if (s_assets.audioReady) {
        for (int i = 0; i < CUE_COUNT; ++i) {
            if (s_assets.cue[i].frameCount > 0) UnloadSound(s_assets.cue[i]);
        }
    }
    memset(&s_assets, 0, sizeof(s_assets));
}

bool BaiDauEpisode_Init(const char *savePath)
{
    if (s.active) return false;
    if (StartEpisode(savePath)) return true;
    ReleaseEpisodeAssets();
    return false;
}

void BaiDauEpisode_Unload(void)
{
    // A cancelled intro owns the prewarmed assets but no story or voice state.
    ReleaseEpisodeAssets();
    if (!s.active) return;
    Voice_Stop();
    if (s.saveFailed) SaveCheckpoint();
    StoryNovel_Shutdown();
    memset(&s, 0, sizeof(s));
}

BaiDauEpisodeView BaiDauEpisode_GetView(void)
{
    return (BaiDauEpisodeView){
        .player = s.player,
        .goal = s.active ? CurrentGoal() : s.player,
        .beatNumber = s.active ? s.beat + 1 : 0,
        .step = s.step,
        .health = s.health,
        .pay = Finished(BEAT_RIVER) ? 20 : 0,
        .rootHits = s.rootHits,
        .harvestMask = s.harvestMask,
        .rootPhase = s.rootPhase,
        .stepClock = s.stepClock,
        .hasTechnique = HasTechnique(),
        .hasCompanion = HasCompanion(),
        .inScene = s.scene != NULL,
        .complete = s.active && s.beat == BEAT_COUNT,
    };
}

static bool IsGuideActive(void)
{
    return s.step == 1 && (s.beat == BEAT_GUAVA || s.beat == BEAT_MASK);
}

static Vector3 GuidePosition(float distance, Vector3 *next)
{
    Vector3 route[7];
    int count;
    if (s.beat == BEAT_GUAVA) {
        route[0] = BaiDau_GetAnchor(BAI_DAU_STREAM);
        route[1] = BaiDau_GetAnchor(BAI_DAU_ENCOUNTER);
        route[2] = Away(BAI_DAU_GUAVA, 1.15f, 0, 1.45f);
        count = 3;
    } else {
        route[0] = BaiDau_GetAnchor(BAI_DAU_HOME_DOOR);
        route[1] = BaiDau_GetAnchor(BAI_DAU_HOME_YARD);
        route[2] = Away(BAI_DAU_HOME_YARD, -8.0f, 0, 2.20f);
        route[3] = Away(BAI_DAU_DINH, -8.0f, 0, 36.0f);
        route[4] = Away(BAI_DAU_DINH, -5.0f, 0, 5.0f);
        route[5] = Away(BAI_DAU_WORKSHOP_PORCH, 2.0f, 0, 7.0f);
        route[6] = Away(BAI_DAU_WORKSHOP_PORCH, 0, 0, 1.03f);
        count = 7;
    }
    for (int i = 1; i < count; ++i) {
        float segment = PlanarDistance(route[i - 1], route[i]);
        if (segment <= 0.001f) continue;
        if (distance <= segment) {
            if (next) *next = route[i];
            Vector3 position = Vector3Lerp(route[i - 1], route[i], distance / segment);
            position.y = MapManager_GetGroundHeightAt(position.x, position.z);
            return position;
        }
        distance -= segment;
    }
    if (next) *next = s.player;
    Vector3 position = route[count - 1];
    position.y = MapManager_GetGroundHeightAt(position.x, position.z);
    return position;
}

static float SmoothBetween(float from, float to, float value)
{
    float t = Clamp((value - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static Vector3 ProcessionPosition(int member, float time)
{
    Vector3 row = Away(BAI_DAU_PROCESSION, (float)(member - 2) * 0.99f, 0.0f,
                       member == 5 ? -1.25f : 0.0f);
    float delay = member == 5 ? 0.0f : 0.84f + (float)member * 0.34f;
    Vector3 stop = Away(BAI_DAU_OFFERING_STONE, 0.52f, 0.0f, 0.23f);
    float walk = Clamp((time - 5.2f - delay) / 6.6f, 0.0f, 1.0f);
    if (time >= 13.15f + delay) {
        Vector3 river = Away(BAI_DAU_OFFERING_STONE, -14.0f, 0.0f, -2.0f);
        float exit = Clamp((time - 13.15f - delay) / 4.2f, 0.0f, 1.0f);
        Vector3 position = Vector3Lerp(stop, river, exit);
        float surface;
        position.y = MapManager_GetWaterInfoAt(position.x, position.z, &surface, NULL) ?
                     Lerp(stop.y, surface - 0.8f, exit) : MapManager_GetGroundHeightAt(position.x, position.z);
        return position;
    }
    Vector3 position = Vector3Lerp(row, stop, walk);
    position.y = MapManager_GetGroundHeightAt(position.x, position.z);
    return position;
}

static Vector3 BoatPosition(float time)
{
    float travel = Clamp((time - 5.8f) / 5.4f, 0.0f, 1.0f);
    Vector3 at = Away(BAI_DAU_RIVER, -9.0f - 1.85f * travel, -0.32f, 1.10f - 4.60f * travel);
    for (int i = 0; i < 9; ++i) {
        float surface;
        if (MapManager_GetWaterInfoAt(at.x, at.z, &surface, NULL)) {
            at.y = surface + 0.13f;
            break;
        }
        if (i < 8) at.x -= 1.25f;
    }
    return at;
}

static void SetNightCamera(Camera3D *camera)
{
    float t = s.sceneClock;
    Vector3 eye = Away(BAI_DAU_HOME_WINDOW, 0.0f, 1.48f, 0.32f);
    Vector3 row = Away(BAI_DAU_PROCESSION, 0.0f, 1.05f, 0.0f);
    if (t < 5.65f) {
        float focus = SmoothBetween(1.45f, 3.38f, t);
        camera->position = Vector3Lerp(eye, Away(BAI_DAU_PROCESSION, 1.70f, 1.73f, 8.28f), focus);
        camera->target = row;
        camera->fovy = Lerp(49.0f, 37.0f, focus);
    } else if (t < 10.7f) {
        Vector3 sixth = ProcessionPosition(5, t);
        camera->position = Vector3Add(sixth, (Vector3){ -3.25f, 2.4f, 6.1f });
        camera->target = Vector3Add(sixth, (Vector3){ 2.0f, 1.0f, -0.80f });
        camera->fovy = 47.0f;
    } else if (t < 14.15f) {
        camera->position = Away(BAI_DAU_OFFERING_STONE, -2.85f, 1.90f, 2.70f);
        camera->target = Away(BAI_DAU_OFFERING_STONE, 0.24f, 0.81f, 0.08f);
        camera->fovy = 35.0f;
    } else if (t < 18.2f) {
        camera->position = Away(BAI_DAU_OFFERING_STONE, 2.90f, 2.2f, 4.8f);
        camera->target = Away(BAI_DAU_OFFERING_STONE, -6.80f, 0.9f, -0.25f);
        camera->fovy = 47.0f;
    } else if (t < 26.3f) {
        camera->position = eye;
        camera->target = Away(BAI_DAU_INCENSE, -0.30f, 0.86f, -0.40f);
        camera->fovy = 47.0f;
    } else {
        camera->position = Away(BAI_DAU_HOME_WINDOW, 1.93f, 1.65f, 2.65f);
        camera->target = Away(BAI_DAU_HOME_WINDOW, 0.23f, 1.27f, -0.25f);
        camera->fovy = 40.0f;
    }
}

static void UpdateEpisodeCamera(Camera3D *camera)
{
    if (!camera) return;
    camera->up = (Vector3){ 0, 1, 0 };
    camera->projection = CAMERA_PERSPECTIVE;
    camera->fovy = 42.0f;
    camera->target = Vector3Add(s.player, (Vector3){ 0, 0.92f, 0 });
    camera->position = Vector3Add(s.player, (Vector3){ 7, 7.8f, 9.5f });
    if (!s.scene) {
        if (PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_WORKSHOP_MASK)) <= 5.0f ||
            PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_WORKSHOP_MIRROR)) <= 4.0f ||
            PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_HOME_WINDOW)) <= 4.0f) {
            camera->position = Vector3Add(s.player, (Vector3){ 1.9f, 4.8f, 2.9f });
        }
        return;
    }

    BaiDauAnchor anchor = s.scene->anchor;
    camera->target = Away(anchor, 0, 1.1f, 0);
    camera->position = Away(anchor, 3.9f, 2.9f, 5.3f);
    switch (s.scene->kind) {
        case SCENE_RIVER:
            camera->position = Away(BAI_DAU_RIVER, 5.3f, 2.8f, 3.5f);
            camera->target = Away(BAI_DAU_RIVER, -2.4f, 0.9f, -0.4f);
            if (s.sceneClock >= 5.8f && s.sceneClock < 11.2f) {
                Vector3 boat = BoatPosition(s.sceneClock);
                boat.y += 0.94f;
                camera->target = boat;
            }
            break;
        case SCENE_MIRROR:
            camera->position = Away(anchor, 1.5f, 1.66f, 1.73f);
            camera->target = Away(anchor, 0, 0.90f, 0);
            break;
        case SCENE_MASK:
            camera->position = Away(anchor, -0.70f, 1.5f, 1.68f);
            camera->target = Away(anchor, 0, 0.85f, 0);
            if (s.sceneClock >= 9.0f) camera->target = Away(BAI_DAU_WORKSHOP_MIRROR, 0, 1.25f, 0);
            break;
        case SCENE_NIGHT:
            SetNightCamera(camera);
            break;
        default:
            break;
    }
}

static void UpdateCastAnimation(float dt, bool guideMoved)
{
    for (int i = 0; i < CAST_COUNT; ++i) {
        if (!s_assets.cast[i].ready) continue;
        CharacterAnimSlot slot = CHAR_ANIM_IDLE;
        if (guideMoved && (i == CAST_TI || i == CAST_HANH || i == CAST_DUC)) {
            slot = CHAR_ANIM_WALK;
        } else if (i == CAST_ONG_TU && s.scene && s.scene->kind == SCENE_NIGHT &&
                   s.sceneClock >= 18.2f && s.sceneClock < 20.01f) {
            slot = CHAR_ANIM_WALK;
        }
        CharacterModel_UpdateLocomotion(&s_assets.cast[i].figure.animState, dt, slot);
    }
}

static void AdvanceEpisode(Camera3D *camera, Vector3 *openWorldPlayer, float dt, BaiDauEpisodeInput input)
{
    if (!s.active) return;
    bool wasInScene = s.scene != NULL;
    if (openWorldPlayer && camera && !wasInScene) {
        s.openWorldCamera = *camera;
        s.hasOpenWorldCamera = true;
    }
    if (openWorldPlayer) s.player = *openWorldPlayer;
    input.interact = input.interact || s.interactRequested;
    input.skip = input.skip || s.sceneSkipRequested;
    s.interactRequested = false;
    s.sceneSkipRequested = false;
    dt = Clamp(dt, 0.0f, 0.12f);
    s.lifeClock += dt;
    const float previousGuideDistance = s.guideDistance;
    if (s.scene) {
        UpdateScene(dt, input.skip);
    } else {
        if (!openWorldPlayer && s.health > 0) MovePlayer(input.move, input.sprint, input.guard, dt);
        if (s.beat < BEAT_COUNT) {
            UpdateObjective(input, dt);
            if (IsGuideActive() && PlanarDistance(s.player, GuidePosition(s.guideDistance, NULL)) < 15.5f) {
                s.guideDistance += dt * 4.4f;
            }
            s.heldGuard = input.guard;
        }
    }
    if (HasCompanion()) {
        Vector3 shoulder = Vector3Add(s.player, (Vector3){ -0.44f, 1.25f, 0.35f });
        s.companion = Vector3Lerp(s.companion, shoulder, Clamp(dt * 6.0f, 0.0f, 1.0f));
    }
    if (s_assets.audioReady && s_assets.cue[CUE_RIVER].frameCount > 0) {
        float distance = PlanarDistance(s.player, BaiDau_GetAnchor(BAI_DAU_RIVER));
        float volume = s.beat < BEAT_NIGHT ? Clamp(1.0f - distance / 24.0f, 0, 1) : 0;
        Sound river = s_assets.cue[CUE_RIVER];
        if (volume > 0) {
            SetSoundVolume(river, volume * 0.36f);
            if (!IsSoundPlaying(river)) PlaySound(river);
        } else if (IsSoundPlaying(river)) {
            StopSound(river);
        }
    }
    Vector3 focus = s.scene && s.scene->kind == SCENE_NIGHT ?
                    BaiDau_GetAnchor(BAI_DAU_HOME_WINDOW) : s.player;
    BaiDau_SetInteriorFocus(focus);
    if (openWorldPlayer) {
        *openWorldPlayer = s.player;
        if (s.scene) UpdateEpisodeCamera(camera);
        else if (wasInScene && camera && s.hasOpenWorldCamera) *camera = s.openWorldCamera;
    } else {
        UpdateEpisodeCamera(camera);
    }
    s.hasCamera = camera != NULL;
    if (camera) {
        s.cameraPosition = camera->position;
        s.camera = *camera;
    }
    s.characterFrameDt = dt;
    UpdateCastAnimation(dt, s.guideDistance > previousGuideDistance);
}

void BaiDauEpisode_Advance(Camera3D *camera, float dt, BaiDauEpisodeInput input)
{
    AdvanceEpisode(camera, NULL, dt, input);
}

void BaiDauEpisode_AdvanceOpenWorld(Camera3D *camera, Vector3 *playerPosition,
                                    BaiDauEpisodeInput actions, float dt)
{
    if (playerPosition) AdvanceEpisode(camera, playerPosition, dt, actions);
}

static bool DrawAsset(AssetId asset, Vector3 at, float heading, Color tint)
{
    if (s_assets.models[asset].meshCount == 0) return false;
    DrawModelEx(s_assets.models[asset], at, (Vector3){ 0, 1, 0 }, heading,
                (Vector3){ 1, 1, 1 }, tint);
    return true;
}

static Vector3 Raise(Vector3 at, float y)
{
    at.y += y;
    return at;
}

static Color SceneTint(Color original)
{
    if (s.beat >= BEAT_NIGHT) return ColorLerp(original, (Color){ 39, 50, 74, 255 }, 0.34f);
    if (s.beat == BEAT_MASK) return ColorLerp(original, (Color){ 108, 74, 51, 255 }, 0.25f);
    return original;
}

static void Peg(Vector3 from, Vector3 to, float topRadius, float bottomRadius, Color tint)
{
    DrawCylinderEx(from, to, bottomRadius, topRadius, 6, tint);
}

static void DrawPerson(Vector3 at, Vector2 facing, float height, Color fabric,
                       float gait, float attack, bool covered)
{
    Vector3 f = { facing.x, 0, facing.y };
    Vector3 r = { facing.y, 0, -facing.x };
    float width = height * 0.151f;
    Color body = SceneTint(fabric);
    Color skin = SceneTint(s_skin);
    skin.a = fabric.a;
    Color pants = SceneTint(ColorBrightness(fabric, -0.27f));
    Vector3 shoulder = Raise(at, height * 0.79f);
    Vector3 waist = Raise(at, height * 0.52f);
    DrawCylinder(waist, width * 1.20f, width * 0.88f, height * 0.30f, 10, body);
    DrawSphereEx(Raise(at, height * 0.918f), height * 0.089f, 6, 9, skin);
    if (!covered) {
        DrawSphereEx(Vector3Subtract(Raise(at, height * 0.946f), Vector3Scale(f, height * 0.024f)),
                     height * 0.081f, 5, 8, s_earth);
    }
    for (int i = -1; i <= 1; i += 2) {
        Vector3 hip = Vector3Add(waist, Vector3Scale(r, width * 0.47f * i));
        Vector3 heel = Vector3Add(Raise(at, height * 0.050f), Vector3Scale(r, width * 0.56f * i));
        heel = Vector3Add(heel, Vector3Scale(f, gait * i));
        if (i == 1 && attack < 0.0f) {
            heel = Vector3Add(heel, Vector3Scale(f, -0.68f * attack));
            heel.y -= 0.24f * attack;
        }
        Peg(hip, heel, width * 0.37f, width * 0.43f, pants);
        Vector3 sleeve = Vector3Add(shoulder, Vector3Scale(r, width * 0.95f * i));
        Vector3 hand = Vector3Add(Raise(at, height * 0.53f), Vector3Scale(r, width * 1.09f * i));
        float armStrike = i == 1 ? fmaxf(0.0f, attack) : 0.0f;
        hand = Vector3Add(hand, Vector3Scale(f, -gait * i + 0.70f * armStrike));
        hand.y += 0.35f * armStrike;
        Peg(sleeve, hand, width * (covered ? 0.65f : 0.25f), width * 0.40f, body);
        if (!covered) DrawSphereEx(hand, width * 0.24f, 4, 6, skin);
    }
}

static float Heading(Vector2 face)
{
    return atan2f(face.x, face.y) * RAD2DEG;
}

static Vector2 FacingToward(Vector3 at, Vector3 target)
{
    Vector2 delta = { target.x - at.x, target.z - at.z };
    return Vector2LengthSqr(delta) > 0.0001f ? Vector2Normalize(delta) : (Vector2){ 0, 1 };
}

static bool CastSphereVisible(Vector3 center, float radius)
{
    if (!s.hasCamera || s.camera.projection != CAMERA_PERSPECTIVE) return true;
    Vector3 toCenter = Vector3Subtract(center, s.camera.position);
    Vector3 fwd = Vector3Subtract(s.camera.target, s.camera.position);
    float fwdLenSq = Vector3LengthSqr(fwd);
    if (fwdLenSq <= 1e-8f) return true;
    fwd = Vector3Scale(fwd, 1.0f / sqrtf(fwdLenSq));
    float depth = Vector3DotProduct(toCenter, fwd);
    if (depth < -radius) return false;
    Vector3 right = Vector3CrossProduct(fwd, s.camera.up);
    float rightLenSq = Vector3LengthSqr(right);
    if (rightLenSq <= 1e-8f) return true;
    right = Vector3Scale(right, 1.0f / sqrtf(rightLenSq));
    Vector3 up = Vector3CrossProduct(right, fwd);
    float tanHalfV = tanf(Clamp(s.camera.fovy, 10.0f, 170.0f) * 0.5f * DEG2RAD);
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    float aspect = (sw > 0 && sh > 0) ? ((float)sw / (float)sh) : (16.0f / 9.0f);
    float tanHalfH = tanHalfV * fmaxf(aspect, 1.0f);
    float x = fabsf(Vector3DotProduct(toCenter, right));
    float y = fabsf(Vector3DotProduct(toCenter, up));
    float secH = sqrtf(1.0f + tanHalfH * tanHalfH);
    float secV = sqrtf(1.0f + tanHalfV * tanHalfV);
    if (x > fmaxf(depth, 0.0f) * tanHalfH + radius * secH) return false;
    if (y > fmaxf(depth, 0.0f) * tanHalfV + radius * secV) return false;
    return true;
}

static void DrawCast(CastId id, Vector3 at, Vector2 facing, float gait, float attack, float tilt)
{
    if (s.hasCamera) {
        if (PlanarDistance(at, s.cameraPosition) > 48.0f) return;
        if (!CastSphereVisible((Vector3){ at.x, at.y + 0.9f, at.z }, 2.2f)) return;
    }

    const CastDef *def = &s_castDefs[id];
    CastMember *member = &s_assets.cast[id];
    if (!member->ready) {
        DrawPerson(at, facing, def->height, def->fallbackFabric, gait, attack, false);
        return;
    }

    ModularInstance *figure = &member->figure;
    float yaw = atan2f(facing.x, facing.y);
    float scale = def->height / 1.78f;
    figure->position = at;
    figure->yaw = yaw;
    figure->scale = scale;
    // ModularInstance_DrawWithState already calls ModularInstance_UpdateCloth;
    // calling it here ran cloth physics twice per villager per frame.
    if (tilt != 0.0f) CharacterModel_SetBodyTilt(tilt, 0.0f, 0.85f);
    ModularInstance_DrawWithState(figure, &figure->animState, at, yaw, scale, SceneTint(WHITE));
    if (tilt != 0.0f) CharacterModel_SetBodyTilt(0.0f, 0.0f, 0.0f);
}

static void NPC(CastId id, BaiDauAnchor anchor, float x, float z)
{
    Vector3 at = Away(anchor, x, 0, z);
    at.y = MapManager_GetGroundHeightAt(at.x, at.z);
    DrawCast(id, at, FacingToward(at, s.player), 0, 0, 0);
}

static void DrawCake(Vector3 at, bool open)
{
    if (DrawAsset(open ? ASSET_CAKE_OPEN : ASSET_CAKE, at, 0, SceneTint(WHITE))) return;
    DrawCube(Raise(at, 0.023f), 0.096f, 0.046f, 0.073f,
             SceneTint(open ? (Color){ 48, 37, 32, 255 } : (Color){ 121, 133, 77, 255 }));
    if (!open) DrawCube(Raise(at, 0.048f), 0.104f, 0.005f, 0.014f, SceneTint(s_bamboo));
}

static void DrawSpirit(Vector3 at, Color core)
{
    at.y += 0.075f * sinf(s.lifeClock * 3.8f);
    if (DrawAsset(ASSET_SPIRIT, at, 0, ColorLerp(WHITE, core, 0.34f))) return;
    // Subtle dark-jade silhouette rim so Tiểu Linh stays readable against bright sky/foliage
    Color rim = { (unsigned char)(core.r / 4), (unsigned char)(core.g / 3), (unsigned char)(core.b / 3), 86 };
    DrawSphereEx(at, 0.152f, 8, 12, rim);
    DrawSphereEx(at, 0.14f, 8, 12, ColorAlpha(core, 0.72f));
    DrawSphereEx(Raise(at, 0.012f), 0.078f, 6, 9, ColorAlpha(ColorLerp(core, WHITE, 0.52f), 0.68f));
    // Internal drifting firefly motes
    Color moteCol = ColorAlpha(ColorLerp(core, (Color){ 255, 240, 175, 255 }, 0.65f), 0.90f);
    for (int m = 0; m < 5; ++m) {
        float ang = s.lifeClock * (1.3f + 0.25f * (float)m) + (float)m * 1.256f;
        float rad = 0.048f + 0.022f * sinf(s.lifeClock * 2.1f + (float)m);
        Vector3 mp = {
            at.x + cosf(ang) * rad,
            at.y + 0.036f * sinf(ang * 1.3f + (float)m),
            at.z + sinf(ang) * rad
        };
        DrawSphereEx(mp, 0.011f, 4, 6, moteCol);
    }
    DrawSphereEx(Vector3Add(at, (Vector3){ -0.045f, 0.035f, 0.119f }), 0.020f, 4, 7, s_earth);
    DrawSphereEx(Vector3Add(at, (Vector3){ 0.045f, 0.035f, 0.119f }), 0.020f, 4, 7, s_earth);
    float sway = 0.028f * sinf(s.lifeClock * 3.1f);
    Vector3 tip = Vector3Add(at, (Vector3){ 0.10f + sway, 0.28f, sway * 0.5f });
    Peg(Raise(at, 0.09f), tip, 0.014f, 0.019f, s_leaf);
    DrawSphereEx(tip, 0.037f, 4, 7, s_mint);
}

static void DrawSprout(void)
{
    Vector3 at = BaiDau_GetAnchor(BAI_DAU_ENCOUNTER);
    DrawSphereEx(Vector3Add(at, (Vector3){ 0.13f, 0.043f, 0.064f }), 0.046f, 5, 7, LIGHTGRAY);
    if (DrawAsset(ASSET_SPROUT, at, 0, WHITE)) return;
    Vector3 tip = Raise(at, 0.19f);
    Peg(at, tip, 0.008f, 0.015f, s_leaf);
    Peg(tip, Vector3Add(tip, (Vector3){ -0.11f, 0.045f, 0 }), 0.018f, 0.012f, GREEN);
    Peg(tip, Vector3Add(tip, (Vector3){ 0.09f, 0.068f, 0.025f }), 0.020f, 0.010f, s_mint);
}

static void DrawRoot(void)
{
    Vector3 at = s.rootPosition;
    Vector2 facing = FacingToward(at, s.player);
    if (s.rootPhase == BAI_DAU_ROOT_WINDUP) {
        DrawCylinder(Raise(at, 0.02f), 0.81f, 0.81f, 0.012f, 24, ColorAlpha(ORANGE, 0.58f));
    }
    if (DrawAsset(ASSET_ROOT, at, Heading(facing), WHITE)) return;
    Color bark = s.rootPhase == BAI_DAU_ROOT_OPEN ? (Color){ 119, 87, 59, 255 } : s_earth;
    Vector3 trunk = Raise(at, 0.47f);
    DrawSphereEx(trunk, 0.31f, 6, 9, bark);
    Vector3 head = Raise(at, 0.79f);
    DrawSphereEx(head, 0.20f, 6, 9, bark);
    Vector3 forward = { facing.x * 0.177f, 0, facing.y * 0.177f };
    Vector3 side = { facing.y, 0, -facing.x };
    for (int i = -1; i <= 1; i += 2) {
        Peg(trunk, Vector3Add(Raise(at, 0.09f), Vector3Scale(side, i * 0.17f)),
            0.085f, 0.11f, bark);
        Vector3 tip = Vector3Add(Raise(at, s.rootPhase == BAI_DAU_ROOT_WINDUP ? 0.89f : 0.28f),
                                 Vector3Scale(side, i * 0.48f));
        Peg(trunk, tip, 0.078f, 0.13f, bark);
        Vector3 eye = Vector3Add(Vector3Add(Raise(head, 0.045f), forward), Vector3Scale(side, i * 0.071f));
        DrawSphereEx(eye, 0.030f, 4, 6, s_mint);
    }
}

static void DrawMask(AssetId asset, Vector3 at, Vector2 face)
{
    if (DrawAsset(asset, at, Heading(face), SceneTint(WHITE))) return;
    const Color expressionColors[] = {
        { 180, 102, 72, 255 }, { 143, 60, 51, 255 }, { 174, 150, 127, 255 },
        { 97, 112, 116, 255 }, { 178, 128, 77, 255 },
    };
    Color wood = asset < ASSET_MASK_HEWN ? expressionColors[asset - ASSET_MASK_1] : s_maskWood;
    Vector3 side = { face.y, 0, -face.x };
    Vector3 forward = { face.x, 0, face.y };
    DrawSphereEx(at, 0.148f, 6, 10, SceneTint(wood));
    Vector3 front = Vector3Add(at, Vector3Scale(forward, 0.128f));
    if (asset != ASSET_MASK_HEWN) {
        for (int i = -1; i <= 1; i += 2) {
            float eyeHeight = asset == ASSET_MASK_2 ? 0.025f + 0.02f * i : 0.050f;
            Vector3 eye = Vector3Add(Raise(front, eyeHeight), Vector3Scale(side, 0.061f * i));
            DrawSphereEx(eye, 0.033f, 5, 8, (Color){ 28, 24, 29, 255 });
        }
    }
    if (asset >= ASSET_MASK_HEWN) return;
    Color carved = (Color){ 33, 24, 25, 255 };
    if (asset == ASSET_MASK_4 || asset == ASSET_MASK_5) {
        float opening = asset == ASSET_MASK_5 ? 0.037f : 0.025f;
        DrawSphereEx(Raise(front, -0.052f), opening, 5, 8, carved);
    } else {
        float centerDepth = asset == ASSET_MASK_1 ? -0.082f :
                            asset == ASSET_MASK_3 ? -0.046f : -0.065f;
        float cornerDepth = asset == ASSET_MASK_1 ? -0.048f :
                            asset == ASSET_MASK_3 ? -0.075f : -0.067f;
        Vector3 middle = Raise(front, centerDepth);
        for (int i = -1; i <= 1; i += 2) {
            Vector3 corner = Vector3Add(Raise(front, cornerDepth), Vector3Scale(side, i * 0.061f));
            Peg(corner, middle, 0.012f, 0.009f, carved);
        }
    }
    for (int i = -1; i <= 1; i += 2) {
        float inward = asset == ASSET_MASK_2 ? 0.067f : 0.092f;
        float outward = asset == ASSET_MASK_2 ? 0.095f : 0.082f;
        Vector3 innerBrow = Vector3Add(Raise(front, inward), Vector3Scale(side, i * 0.034f));
        Vector3 outerBrow = Vector3Add(Raise(front, outward), Vector3Scale(side, i * 0.099f));
        Peg(outerBrow, innerBrow, 0.010f, 0.008f, SceneTint(ColorBrightness(wood, -0.25f)));
    }
}

static Vector3 LeveledBetween(Vector3 a, Vector3 b, float k)
{
    Vector3 at = Vector3Lerp(a, b, Clamp(k, 0.0f, 1.0f));
    at.y = MapManager_GetGroundHeightAt(at.x, at.z);
    return at;
}

static void DrawProcession(void)
{
    float t = s.sceneClock;
    Vector3 window = BaiDau_GetAnchor(BAI_DAU_HOME_WINDOW);
    Vector3 river = Away(BAI_DAU_OFFERING_STONE, -14.0f, 0.0f, -2.0f);
    for (int i = 0; i <= 5; ++i) {
        bool sixth = i == 5;
        if (sixth && t < 5.02f) continue;
        float delay = sixth ? 0.0f : 0.84f + (float)i * 0.34f;
        if (t >= 17.35f + delay) continue;
        Vector3 actor = ProcessionPosition(i, t);
        bool inMotion = (t > 5.2f + delay && t < 11.8f + delay) || t > 13.15f + delay;
        Vector2 posture = inMotion || sixth ? FacingToward(actor, river) : (Vector2){ 0.0f, -1.0f };
        Vector2 maskFacing = !sixth && t > 3.46f && t < 5.2f + delay ? FacingToward(actor, window) : posture;
        float gait = inMotion ? 0.13f * sinf(t * 11.3f - (float)i * 0.43f) : 0.0f;
        float bend = 0.0f;
        if (sixth && t >= 11.8f && t <= 13.15f) {
            bend = sinf(3.14159f * (t - 11.8f) / (13.15f - 11.8f));
        }
        actor.y -= 0.35f * bend;
        if (!DrawAsset(ASSET_ROBE, actor, Heading(posture), SceneTint((Color){ 100, 104, 119, 255 }))) {
            DrawPerson(actor, posture, 1.66f, (Color){ 63, 63, 76, 255 }, gait, bend * 0.38f, true);
        }
        Vector3 mask = Vector3Add(Raise(actor, 1.54f),
                                  (Vector3){ maskFacing.x * 0.15f, -0.10f * bend, maskFacing.y * 0.15f });
        DrawMask(sixth ? ASSET_MASK_SIXTH : (AssetId)(ASSET_MASK_1 + i), mask, maskFacing);
        if (sixth && t >= 12.35f) {
            Vector3 hand = Vector3Add(Raise(actor, 0.96f), (Vector3){
                posture.x * 0.34f + posture.y * 0.26f, 0.0f,
                posture.y * 0.34f - posture.x * 0.26f,
            });
            Vector3 parcel = Vector3Lerp(Away(BAI_DAU_OFFERING_STONE, 0.0f, 0.62f, 0.0f),
                                      hand, SmoothBetween(12.35f, 13.0f, t));
            DrawCake(parcel, false);
        }
    }
}

static void DrawBoatMemory(void)
{
    if (!s.scene || s.scene->kind != SCENE_RIVER || s.sceneClock < 5.8f || s.sceneClock >= 11.2f) return;
    float t = (s.sceneClock - 5.8f) / 5.4f;
    Vector3 at = BoatPosition(s.sceneClock);
    float alpha = 0.48f * Clamp(fminf(t, 1 - t) * 12.0f, 0, 1);
    Color mist = ColorAlpha((Color){ 218, 212, 186, 255 }, alpha);
    if (!DrawAsset(ASSET_BOAT, at, -23, mist)) {
        const Vector2 outline[] = {
            { 0.0f, -2.20f }, { 0.63f, -1.24f }, { 0.68f, 1.20f },
            { 0.0f, 2.18f }, { -0.68f, 1.20f }, { -0.63f, -1.24f },
        };
        Color planks = ColorAlpha((Color){ 180, 162, 136, 255 }, alpha);
        for (int i = 0; i < 6; ++i) {
            Vector2 a = outline[i];
            Vector2 b = outline[(i + 1) % 6];
            Vector3 edgeA = Vector3Add(at, (Vector3){ a.x, 0.35f, a.y });
            Vector3 edgeB = Vector3Add(at, (Vector3){ b.x, 0.35f, b.y });
            Vector3 baseA = Vector3Add(at, (Vector3){ a.x * 0.67f, 0.05f, a.y * 0.84f });
            Vector3 baseB = Vector3Add(at, (Vector3){ b.x * 0.67f, 0.05f, b.y * 0.84f });
            DrawTriangle3D(baseA, edgeA, edgeB, planks);
            DrawTriangle3D(baseA, edgeB, baseB, planks);
            DrawTriangle3D(Raise(at, 0.22f), edgeB, edgeA, mist);
        }
    }
    DrawPerson(Raise(at, 0.22f), (Vector2){ 0.8f, 0.6f }, 1.68f,
               ColorAlpha((Color){ 142, 117, 94, 255 }, alpha), 0, 0, true);
    DrawCylinder(Raise(at, 1.96f), 0.03f, 0.25f, 0.12f, 12, mist);
    Peg(Vector3Add(at, (Vector3){ 0.58f, 1.65f, 0.20f }),
        Vector3Add(at, (Vector3){ 1.25f, -0.36f, 0.40f }), 0.019f, 0.028f, mist);
    // Warm golden memory motes drifting upward & dispersing as the vision fades
    Color goldMote = ColorAlpha((Color){ 246, 212, 128, 255 }, alpha * 1.45f);
    for (int i = 0; i < 8; ++i) {
        float ph = (float)i * 0.785f + s.sceneClock * 1.1f;
        float spread = 0.65f + t * 0.85f;
        Vector3 mp = {
            at.x + cosf(ph) * spread,
            at.y + 0.35f + fmodf(s.sceneClock * 0.42f + (float)i * 0.31f, 2.1f),
            at.z + sinf(ph) * (spread * 1.35f)
        };
        DrawSphereEx(mp, 0.028f * (1.1f - 0.5f * t), 4, 6, goldMote);
    }
}

static void DrawVillagers(void)
{
    NPC(CAST_BA_CHIN, BAI_DAU_CAKE, -1.3f, 0.75f);
    if (s.beat == BEAT_LESSON || (s.scene && s.scene->kind == SCENE_SPAR)) {
        NPC(CAST_ONG_TU, BAI_DAU_TRAINING, -1.35f, -0.35f);
    } else {
        NPC(CAST_ONG_TU, BAI_DAU_DINH, -0.85f, 1.05f);
    }
    if (s.beat <= BEAT_MESSAGE) {
        NPC(CAST_BA_LUU, BAI_DAU_CAKE, 0.95f, 0.18f);
        if (s.beat == BEAT_MESSAGE) NPC(CAST_DUC, BAI_DAU_CAKE, 1.95f, 1.35f);
    }
    if (s.beat <= BEAT_CARVER) {
        NPC(CAST_ONG_PHAC, BAI_DAU_WORKSHOP_PORCH, -0.9f, -0.26f);
    }
    if (s.beat == BEAT_GUAVA && s.step == 0) {
        NPC(CAST_TI, BAI_DAU_STREAM, 0.85f, 0.45f);
    }
    if (IsGuideActive() && !s.scene) {
        Vector3 toward;
        Vector3 at = GuidePosition(s.guideDistance, &toward);
        Vector2 facing = FacingToward(at, toward);
        float stride = PlanarDistance(s.player, at) < 15.5f ? 0.15f * sinf(s.guideDistance * 7.0f) : 0;
        if (s.beat == BEAT_GUAVA) {
            DrawCast(CAST_TI, at, facing, stride, 0, 0);
        } else {
            DrawCast(CAST_HANH, at, facing, stride, 0, 0);
            Vector3 ahead;
            Vector3 duc = GuidePosition(fmaxf(0.0f, s.guideDistance - 1.3f), &ahead);
            DrawCast(CAST_DUC, duc, FacingToward(duc, ahead), -stride, 0, 0);
        }
    }
    if ((s.scene && s.scene->kind == SCENE_GUAVA) || s.beat == BEAT_NAME || s.beat == BEAT_ROOT) {
        if (s.beat == BEAT_ROOT && s.step >= 1) {
            NPC(CAST_TI, BAI_DAU_ENCOUNTER, 3.3f, -1.55f);
        } else {
            NPC(CAST_TI, BAI_DAU_GUAVA, 0.57f, 1.25f);
        }
    }
    if (s.beat == BEAT_RIVER) {
        NPC(CAST_BA_LUU, BAI_DAU_OFFERING_STONE, 1.20f, 0.1f);
    }
    if (s.beat == BEAT_MASK && s.step == 0) {
        NPC(CAST_DUC, BAI_DAU_HOME_DOOR, -1.0f, 0.72f);
        NPC(CAST_HANH, BAI_DAU_HOME_DOOR, 1.1f, 0.90f);
        NPC(CAST_COI, BAI_DAU_HOME_DOOR, -0.4f, -1.5f);
        NPC(CAST_TU, BAI_DAU_HOME_DOOR, 1.7f, -1.25f);
    }
    if (s.beat == BEAT_MASK && s.step >= 1) {
        NPC(CAST_ONG_PHAC, BAI_DAU_WORKSHOP_MIRROR, -0.80f, -0.45f);
        if (s.step == 2 || s.scene) {
            NPC(CAST_HANH, BAI_DAU_WORKSHOP_MIRROR, -1.72f, 0.85f);
            NPC(CAST_DUC, BAI_DAU_WORKSHOP_MIRROR, -1.12f, 1.60f);
        }
    }
    if (s.beat >= BEAT_H2_DAWN) {
        // Hồi 2 Dawn: Ông Phác has vanished completely; Chị Hạnh, Đực & Còi stand outside the workshop
        NPC(CAST_HANH, BAI_DAU_WORKSHOP_PORCH, -0.85f, 0.65f);
        NPC(CAST_DUC, BAI_DAU_WORKSHOP_PORCH, 1.15f, 0.95f);
        NPC(CAST_COI, BAI_DAU_WORKSHOP_PORCH, 1.75f, 0.25f);
    }
}

static void DrawStoryProps(void)
{
    if (s.beat <= BEAT_MESSAGE) {
        DrawCake(Away(BAI_DAU_CAKE, -1.1f, 0.68f, 0.55f), false);
        DrawCake(Away(BAI_DAU_CAKE, -0.74f, 0.68f, 0.59f), false);
    }
    if (s.beat == BEAT_CARVER && s.step == 0) {
        DrawMask(ASSET_MASK_HEWN, Away(BAI_DAU_WORKSHOP_PORCH, -0.45f, 0.76f, 0),
                 (Vector2){ 0, 1 });
    } else if ((s.beat == BEAT_MASK && s.step >= 1) || s.beat >= BEAT_H2_DAWN) {
        Vector3 mirror = Away(BAI_DAU_WORKSHOP_MIRROR, 0, 0.97f, 0);
        if (!DrawAsset(ASSET_PROP_MIRROR, mirror, 0, SceneTint(WHITE))) {
            Peg(mirror, Vector3Add(mirror, (Vector3){ 0, 0.0f, 0.039f }), 0.219f, 0.206f,
                (Color){ 118, 104, 71, 255 });
            Peg(Vector3Add(mirror, (Vector3){ 0, 0.0f, 0.043f }),
                Vector3Add(mirror, (Vector3){ 0, 0.0f, 0.048f }), 0.178f, 0.178f,
                (Color){ 148, 147, 129, 255 });
        }
        if (s.scene && s.scene->kind == SCENE_MIRROR) {
            Vector3 face = Vector3Add(mirror, (Vector3){ 0.015f, 0.022f, 0.052f });
            DrawSphereEx(face, 0.094f, 6, 8, ColorAlpha(s_skin, 0.86f));
            DrawSphereEx(Raise(face, 0.045f), 0.087f, 6, 8, ColorAlpha(GRAY, 0.83f));
            DrawSphereEx(Vector3Add(face, (Vector3){ -0.040f, 0.023f, 0.083f }), 0.012f, 4, 6, s_earth);
            DrawSphereEx(Vector3Add(face, (Vector3){  0.040f, 0.023f, 0.083f }), 0.012f, 4, 6, s_earth);
        }
        for (int i = 0; i < 5; ++i) {
            DrawMask((AssetId)(ASSET_MASK_1 + i),
                     Away(BAI_DAU_WORKSHOP_MASK, (i - 2) * 0.30f, 0.78f, -0.31f),
                     (Vector2){ 0, 1 });
        }
        DrawMask(ASSET_MASK_SIXTH, Away(BAI_DAU_WORKSHOP_MASK, -0.02f, 0.79f, 0.26f),
                 (Vector2){ 0, 1 });
        if (s.scene && s.scene->kind == SCENE_MASK) {
            Vector3 lantern = Away(BAI_DAU_WORKSHOP_MASK, 0.62f, 0.92f, 0.29f);
            if (!DrawAsset(ASSET_PROP_LANTERN, lantern, 0, WHITE)) {
                DrawCube(lantern, 0.15f, 0.22f, 0.15f, (Color){ 191, 132, 57, 255 });
                DrawSphereEx(Raise(lantern, 0.06f), 0.086f, 6, 9, GOLD);
            }
            if (s.sceneClock >= 7.25f && s.sceneClock <= 9.2f) {
                Vector3 tear = Away(BAI_DAU_WORKSHOP_MASK, 0.036f,
                                       0.83f - (s.sceneClock - 7.25f) * 0.037f, 0.408f);
                DrawSphereEx(tear, 0.014f, 5, 7, (Color){ 197, 217, 222, 255 });
            }
        }
    }
    if (s.scene && s.scene->kind == SCENE_OINTMENT) {
        Vector3 jar = Away(BAI_DAU_DINH, -0.45f, 0.52f, 0.85f);
        if (!DrawAsset(ASSET_PROP_OINTMENT, jar, 0, WHITE)) {
            DrawCylinder(jar, 0.045f, 0.052f, 0.095f, 10, (Color){ 58, 44, 34, 255 });
        }
    }

    if (s.beat == BEAT_RIVER || s.beat == BEAT_MASK || s.beat == BEAT_NIGHT) {
        Vector3 parcel = Away(BAI_DAU_OFFERING_STONE, 0.0f, 0.62f, 0.0f);
        bool pickedUp = s.scene && s.scene->kind == SCENE_NIGHT && s.sceneClock >= 12.35f;
        if (s.scene && s.scene->kind == SCENE_RIVER) {
            float time = s.sceneClock;
            Vector3 grass = Away(BAI_DAU_OFFERING_STONE, 0.66f, 0.03f, 0.14f);
            Vector3 held = Away(BAI_DAU_OFFERING_STONE, 1.0f, 0.96f, 0.46f);
            if (time < 13.2f) parcel = Vector3Lerp(parcel, grass, SmoothBetween(10.5f, 11.6f, time));
            else if (time < 16.3f) parcel = Vector3Lerp(grass, held, SmoothBetween(13.2f, 13.85f, time));
            else parcel = Vector3Lerp(held, parcel, SmoothBetween(16.3f, 17.1f, time));
        }
        if (!pickedUp) DrawCake(parcel, false);
        if (s.beat == BEAT_RIVER && s.step < 2) {
            DrawCake(Away(BAI_DAU_OFFERING_STONE, 0.13f, 0.62f, 0.16f), true);
        }
    }
    if (s.beat == BEAT_NAME && s.step == 1) {
        Vector3 flute = Away(BAI_DAU_FLUTE, 0, 0.035f, 0);
        if (!DrawAsset(ASSET_FLUTE, flute, 0, WHITE)) {
            Peg(flute, Vector3Add(flute, (Vector3){ 0.28f, 0, 0.12f }), 0.018f, 0.018f, s_bamboo);
        }
    }
    if (s.beat == BEAT_ROOT && s.step == 0 && s_assets.models[ASSET_GAI].meshCount > 0) {
        for (int i = 0; i < 3; ++i) {
            if (!(s.harvestMask & (1u << i))) {
                DrawAsset(ASSET_GAI, BaiDau_GetAnchor((BaiDauAnchor)(BAI_DAU_GAI_1 + i)),
                          i * 29.0f, WHITE);
            }
        }
    }
    if (Finished(BEAT_CARVER) && !Finished(BEAT_RIVER)) {
        Vector3 basket = Vector3Add(s.player, (Vector3){ 0.31f, 0.66f, -0.07f });
        bool filled = (s.harvestMask != 0u) || Finished(BEAT_ROOT);
        AssetId bAsset = (filled && s_assets.models[ASSET_BASKET_FILLED].meshCount > 0)
                             ? ASSET_BASKET_FILLED : ASSET_BASKET;
        if (!DrawAsset(bAsset, basket, 0, WHITE)) {
            DrawCylinder(basket, 0.176f, 0.13f, 0.2f, 12, s_bamboo);
            if (filled) {
                DrawSphereEx(Raise(basket, 0.205f), 0.13f, 5, 8, s_leaf);
            }
        }
    }
}

static void DrawNightIncense(void)
{
    bool ritual = s.scene && s.scene->kind == SCENE_NIGHT && s.sceneClock >= 18.2f;
    if (!ritual && !Finished(BEAT_NIGHT)) return;
    Vector3 incense = BaiDau_GetAnchor(BAI_DAU_INCENSE);
    if (ritual && s.sceneClock < 25.9f) {
        float time = s.sceneClock;
        float approach = SmoothBetween(18.2f, 20.01f, time);
        Vector3 stand = Away(BAI_DAU_INCENSE, -0.48f, 0, -0.42f);
        Vector3 monk = LeveledBetween(Away(BAI_DAU_INCENSE, 2.25f, 0, -2.4f), stand, approach);
        float bow = SmoothBetween(19.6f, 20.2f, time) * (1.0f - SmoothBetween(20.75f, 21.42f, time));
        monk.y -= 0.32f * bow;
        Vector3 look = time > 23.2f ? BaiDau_GetAnchor(BAI_DAU_HOME_WINDOW) : incense;
        DrawCast(CAST_ONG_TU, monk, FacingToward(monk, look),
                 (1.0f - approach) * sinf(time * 12.0f) * 0.18f, 0.30f * bow, 0.55f * bow);
        if (time < 20.2f) {
            Vector3 stick = Vector3Lerp(Vector3Add(monk, (Vector3){ 0.29f, 0.91f, 0.11f }),
                                       incense, bow);
            Peg(stick, Raise(stick, 0.31f), 0.012f, 0.018f, s_earth);
            DrawSphereEx(Raise(stick, 0.32f), 0.027f, 5, 7, (Color){ 236, 118, 59, 255 });
        }
    }
    if (!ritual || s.sceneClock >= 20.2f) {
        if (!DrawAsset(ASSET_PROP_INCENSE_STICK, incense, 0, WHITE)) {
            Peg(incense, Raise(incense, 0.31f), 0.012f, 0.018f, s_earth);
        }
        DrawSphereEx(Raise(incense, 0.32f), 0.027f, 5, 7, (Color){ 236, 118, 59, 255 });
        DrawSphereEx(Raise(incense, 0.32f), 0.058f, 5, 7, ColorAlpha((Color){ 245, 108, 48, 255 }, 0.28f));
        // Rising incense smoke curl
        for (int w = 0; w < 4; ++w) {
            float cyc = fmodf(s.lifeClock * 0.38f + (float)w * 0.25f, 1.0f);
            Vector3 sp = {
                incense.x + 0.055f * sinf(cyc * 5.2f + (float)w),
                incense.y + 0.36f + cyc * 0.68f,
                incense.z + 0.042f * cosf(cyc * 4.4f + (float)w)
            };
            float rad = 0.022f + cyc * 0.052f;
            float a = (1.0f - cyc) * 0.30f;
            DrawSphereEx(sp, rad, 5, 7, ColorAlpha((Color){ 208, 214, 220, 255 }, a));
        }
    }
}

void BaiDauEpisode_DrawOpenWorld3D(void)
{
    if (!s.active) return;
    bool windowScene = s.scene && s.scene->kind == SCENE_NIGHT;
    if (s.beat < BEAT_NIGHT || s.beat >= BEAT_H2_DAWN) DrawVillagers();
    DrawStoryProps();
    if (s.beat == BEAT_ROOT && s.step == 2) DrawRoot();
    if (Finished(BEAT_ROOT) || (s.scene && s.scene->kind == SCENE_SPROUT)) DrawSprout();

    bool firstAppearance = s.scene && s.scene->kind == SCENE_GUAVA && s.sceneClock >= 2.5f;
    if (firstAppearance || (s.beat == BEAT_NAME && s.step == 0)) {
        Vector3 at = Away(BAI_DAU_GUAVA, -0.24f, 1.44f, 0.69f);
        Color tint = s.scene && s.scene->kind == SCENE_NAME && s.sceneClock > 4.4f ?
            (Color){ 235, 210, 122, 255 } : s_mint;
        DrawSpirit(at, tint);
    } else if (windowScene) {
        Vector3 at = s.sceneClock < 26.3f ?
            Away(BAI_DAU_HOME_WINDOW, 0.40f, 1.24f, -0.60f) :
            Away(BAI_DAU_HOME_WINDOW, 0.32f, 1.08f, 1.15f);
        DrawSpirit(at, (Color){ 134, 192, 209, 255 });
    } else if (HasCompanion()) {
        Vector3 at = s.companion;
        if (s.scene && s.scene->kind == SCENE_SPROUT) at = Away(BAI_DAU_ENCOUNTER, -0.25f, 0.58f, 0);
        Color tint = s.beat >= BEAT_MASK ? (Color){ 134, 192, 209, 255 } : s_mint;
        if (s.scene && s.scene->kind == SCENE_MASK && s.sceneClock >= 4.0f) {
            tint = (Color){ 111, 142, 153, 255 };
        }
        DrawSpirit(at, tint);
    }

    DrawBoatMemory();
    if (windowScene) DrawProcession();
    DrawNightIncense();
}

bool BaiDauEpisode_IsActive(void)
{
    return s.active;
}

bool BaiDauEpisode_IsSceneActive(void)
{
    return s.active && s.scene != NULL;
}

bool BaiDauEpisode_GetOpenWorldQuest(StoryQuestDef *out)
{
    if (!out || !s.active || s.beat >= BEAT_COUNT) return false;

    const StoryBeat *beat = s.beats[s.beat];
    const char *prompt = CurrentPrompt();
    if (prompt && strncmp(prompt, "[F] ", 4) == 0) prompt += 4;
    if (s.beat == BEAT_ROOT && s.step == 0) {
        unsigned n = (s.harvestMask & 1u) + ((s.harvestMask >> 1) & 1u) + ((s.harvestMask >> 2) & 1u);
        snprintf(s.objectiveText, sizeof(s.objectiveText), "Hái lá gai %u/3", n);
        prompt = s.objectiveText;
    } else if (s.beat == BEAT_ROOT && s.step == 2 && s.health > 0) {
        snprintf(s.objectiveText, sizeof(s.objectiveText), "%s · %d/3",
                 s.rootPhase == BAI_DAU_ROOT_WINDUP ? "F · Gạt cú quét" :
                 s.rootPhase == BAI_DAU_ROOT_OPEN ? "X/C · Phản công" : "Quan sát sinh vật",
                 s.rootHits);
        prompt = s.objectiveText;
    }

    static const char *const kEpTitles[15] = {
        "Chương I",
        "Hồi 1 · Người không có tên",
        "Hồi 2 · Chiếc mặt nạ thứ sáu",
        "Hồi 3 · Đêm hội bên kia sông",
        "Hồi 4 · Điệu múa của người vô diện",
        "Hồi 5 · Đường qua núi Mắt Rồng",
        "Hồi 6 · Dưới mái điện Lam Kinh",
        "Hồi 7 · Lưỡi kiếm dưới đáy giếng",
        "Hồi 8 · Tiếng búa của người thợ trẻ",
        "Hồi 9 · Mạch nước dưới rừng lim",
        "Hồi 10 · Người thợ không nghe thấy tiếng đàn",
        "Hồi 11 · Ngày hội không có tiếng",
        "Hồi 12 · Mộc Âm",
        "Hồi 13 · Lưỡi kiếm trở về với nước",
        "Hồi 14 · Qua những mái nhà màu chàm",
    };
    const int epIdx = (beat->episodeNum >= 1 && beat->episodeNum <= 14) ? beat->episodeNum : 0;
    const char *pName = PlayerProfile_GetDisplayName();
    char actKey[16];
    snprintf(actKey, sizeof(actKey), "act_%d", epIdx);
    *out = (StoryQuestDef){
        .questId = -1,
        .actNumber = beat->episodeNum,
        .actTitleVN = StoryLoc_GetString(actKey, kEpTitles[epIdx]),
        .titleVN = StoryName_Subst(beat->title, pName, s_subTitleBuf, sizeof(s_subTitleBuf)),
        .objectiveTextVN = StoryName_Subst(prompt ? prompt : beat->objective, pName, s_subObjBuf, sizeof(s_subObjBuf)),
        .summaryVN = StoryName_Subst(beat->objective, pName, s_subLineBuf, sizeof(s_subLineBuf)),
        .objType = STORY_OBJ_TALK_NPC,
    };
    return true;
}

static float ComputeUtf8RevealBytes(const char *text, float elapsedSec)
{
    if (!text || !text[0]) return 0.0f;
    size_t len = strlen(text);
    if (elapsedSec < 0.0f) elapsedSec = 0.0f;
    size_t target = (size_t)(elapsedSec * 72.0f) + 6u;
    if (target >= len) return (float)len;
    while (target > 0 && ((unsigned char)text[target] & 0xC0u) == 0x80u) target--;
    return (float)target;
}

bool BaiDauEpisode_GetOpenWorldDialogue(StoryDialogueView *out)
{
    if (!out || !BaiDauEpisode_IsSceneActive()) return false;
    const int capIdx = ActiveCaptionIndex();
    const Caption *caption = (capIdx >= 0 && s.scene) ? &s.scene->captions[capIdx] : NULL;
    const char *speaker = caption && caption->speaker ? caption->speaker : "";
    const char *line = caption ? caption->line : "";
    float capStart = caption ? caption->start : 0.0f;
    if (caption && s.scene) {
        char lineKey[64];
        snprintf(lineKey, sizeof(lineKey), "%s_%d", s_sceneIds[s.scene->kind], capIdx);
        const char *locSpeaker = speaker;
        line = StoryLoc_GetLine(lineKey, &locSpeaker, speaker, line);
        speaker = (locSpeaker && locSpeaker[0]) ? locSpeaker : "";
    }
    const char *pName = PlayerProfile_GetDisplayName();
    speaker = StoryName_Subst(StoryName_SubstSpeaker(speaker, pName), pName, s_subSpeakerBuf, sizeof(s_subSpeakerBuf));
    line = StoryName_Subst(line, pName, s_subLineBuf, sizeof(s_subLineBuf));
    *out = (StoryDialogueView){
        .open = true,
        .speakerName = speaker,
        .fullText = line,
        .revealChars = ComputeUtf8RevealBytes(line, s.sceneClock - capStart),
        .timedScene = true,
    };
    return true;
}

bool BaiDauEpisode_GetOpenWorldGuide(Vector3 *out)
{
    if (!s.active || s.scene || (s.beat == BEAT_ROOT && s.step == 2)) return false;
    if (out) *out = s.beat < BEAT_COUNT ? CurrentGoal() : BaiDau_GetLamKinhEntrance();
    return true;
}

const char *BaiDauEpisode_GetOpenWorldPrompt(Vector3 playerPosition)
{
    if (!s.active || s.scene || s.beat >= BEAT_COUNT) return NULL;
    if (s.beat == BEAT_ROOT && s.step == 2 && s.health == 0) return "[F] Nghỉ và thử lại";
    const char *prompt = CurrentPrompt();
    if (PlanarDistance(playerPosition, CurrentGoal()) <= 2.30f &&
        prompt && strncmp(prompt, "[F] ", 4) == 0) {
        return prompt;
    }
    return NULL;
}

bool BaiDauEpisode_RequestOpenWorldInteract(Vector3 playerPosition)
{
    if (!BaiDauEpisode_GetOpenWorldPrompt(playerPosition)) return false;
    s.interactRequested = true;
    return true;
}

void BaiDauEpisode_SkipScene(void)
{
    if (BaiDauEpisode_IsSceneActive()) s.sceneSkipRequested = true;
}

int BaiDauEpisode_GetTotalBeats(void)
{
    return BEAT_COUNT;
}

bool BaiDauEpisode_ConsumeChapter1JustCompleted(void)
{
    if (!s_ch1JustCompleted) return false;
    s_ch1JustCompleted = false;
    return true;
}

void BaiDauEpisode_GetChapterProgress(int *outCompletedBeats, int *outTotalBeats,
                                      int *outCurrentEpisode, int *outTotalEpisodes)
{
    int completed = 0;
    int ep = 1;
    if (s.active) {
        completed = s.beat;
        if (completed < 0) completed = 0;
        if (completed > BEAT_COUNT) completed = BEAT_COUNT;
        ep = BaiDauEpisode_GetCurrentEpisode();
    } else if (PlayerProfile_IsChapter1Completed()) {
        completed = BEAT_COUNT;
        ep = 14;
    }
    if (outCompletedBeats) *outCompletedBeats = completed;
    if (outTotalBeats) *outTotalBeats = BEAT_COUNT;
    if (outCurrentEpisode) *outCurrentEpisode = ep;
    if (outTotalEpisodes) *outTotalEpisodes = 14;
}

void BaiDauEpisode_ResetSaveFile(const char *savePath)
{
    s_ch1JustCompleted = false;
    if (savePath && savePath[0] != '\0') {
        (void)remove(savePath);
    }
    if (StoryNovel_IsLoaded()) {
        StoryNovel_ResetProgress();
    }
}

int BaiDauEpisode_GetCurrentEpisode(void)
{
    if (s.beat < BEAT_H2_DAWN) return 1;
    if (s.beat < BEAT_H3_OAR_PREP) return 2;
    if (s.beat < BEAT_H4_ONG_DO) return 3;
    if (s.beat < BEAT_H5_TROUGH) return 4;
    if (s.beat < BEAT_H6_ARRIVAL) return 5;
    if (s.beat < BEAT_H7_PARCEL) return 6;
    if (s.beat < BEAT_H8_KIM_PHONG) return 7;
    if (s.beat < BEAT_H9_MACH_NUOC) return 8;
    if (s.beat < BEAT_H10_ONG_HOE) return 9;
    if (s.beat < BEAT_H11_HOA_DIEM) return 10;
    if (s.beat < BEAT_H12_MOC_AM) return 11;
    if (s.beat < BEAT_H13_TRA_LUOI) return 12;
    if (s.beat < BEAT_H14_THANH_SAT) return 13;
    return 14;
}

void BaiDauEpisode_DevTeleportToGoal(void)
{
    if (!s.active || s.beat >= BEAT_COUNT) return;
    Vector3 g = CurrentGoal();
    s.player = Grounded((Vector3){ g.x, g.y, g.z + 1.5f });
    s.companion = s.player;
}

void BaiDauEpisode_DevJumpToBeat(int beat1Based)
{
    if (!s.active) return;
    if (beat1Based < 1) beat1Based = 1;
    if (beat1Based > BEAT_COUNT) beat1Based = BEAT_COUNT;
    s.scene = NULL;
    s_lastSpokenCaption = -1;
    Voice_Stop();
    s.beat = (EpisodeBeat)(beat1Based - 1);
    s.step = 0;
    s.stepClock = 0.0f;
    s.trainingFinishes = 0;
    s.harvestMask = 0;
    s.health = 3;
    BaiDauEpisode_DevTeleportToGoal();
    SaveCheckpoint();
}

void BaiDauEpisode_DevJumpToEpisode(int ep1Based)
{
    static const EpisodeBeat kEpStart[14] = {
        BEAT_CAKE,
        BEAT_H2_DAWN,
        BEAT_H3_OAR_PREP,
        BEAT_H4_ONG_DO,
        BEAT_H5_TROUGH,
        BEAT_H6_ARRIVAL,
        BEAT_H7_PARCEL,
        BEAT_H8_KIM_PHONG,
        BEAT_H9_MACH_NUOC,
        BEAT_H10_ONG_HOE,
        BEAT_H11_HOA_DIEM,
        BEAT_H12_MOC_AM,
        BEAT_H13_TRA_LUOI,
        BEAT_H14_THANH_SAT
    };
    if (ep1Based < 1) ep1Based = 1;
    if (ep1Based > 14) ep1Based = 14;
    BaiDauEpisode_DevJumpToBeat((int)kEpStart[ep1Based - 1] + 1);
}

void BaiDauEpisode_DevSkipCurrentBeat(void)
{
    if (!s.active) return;
    if (s.scene) {
        FinishScene();
        return;
    }
    if (s.beat + 1 < BEAT_COUNT) {
        BaiDauEpisode_DevJumpToBeat((int)s.beat + 2);
    } else {
        CompleteBeat();
    }
}

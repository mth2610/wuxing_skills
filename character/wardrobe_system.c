// character/wardrobe_system.c
#include "character/wardrobe_system.h"
#include "character/modular_character.h"
#include "core/resource_manager.h"
#include "raymath.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <stdint.h>
#include <math.h>
#include <limits.h>
#if defined(_WIN32)
// Avoid including windows.h alongside raylib (conflicting API names).
#if defined(_MSC_VER)
__declspec(dllimport) int __stdcall MoveFileExA(const char *, const char *, unsigned long);
#else
__attribute__((dllimport)) int __stdcall MoveFileExA(const char *, const char *, unsigned long);
#endif
#endif

static WardrobeCatalogItem s_catalog[WARDROBE_MAX_CATALOG_ITEMS];
static int s_catalogCount = 0;
static bool s_catalogInitialized = false;
// Fixed-capacity open addressing: catalog entries retain their original stable addresses.
#define WARDROBE_HASH_CAP (2u * WARDROBE_MAX_CATALOG_ITEMS + 1u)
static int s_idIndex[WARDROBE_HASH_CAP]; // index + 1; zero means empty
static size_t Wardrobe_IdHash(const char *id)
{
    uint32_t h = 2166136261u;
    while (*id) h = (h ^ (unsigned char)*id++) * 16777619u;
    return (size_t)h % WARDROBE_HASH_CAP;
}
static size_t Wardrobe_IdBucket(const char *id)
{
    size_t b = Wardrobe_IdHash(id);
    while (s_idIndex[b] && strcmp(s_catalog[s_idIndex[b]-1].id, id) != 0)
        if (++b == WARDROBE_HASH_CAP) b = 0;
    return b;
}
static bool Wardrobe_ValidId(const char *id)
{
    if (!id || !*id) return false;
    for (size_t i=0; i<WARDROBE_ID_MAX_LEN; ++i) if (!id[i]) return true;
    return false;
}
static bool Wardrobe_ValidSlot(ModularSlot slot)
{ return (int)slot >= 0 && (int)slot < MODULAR_SLOT_COUNT; }
static ModularSlot Wardrobe_ItemSlot(const WardrobeCatalogItem *item)
{ return item->itemType == ITEM_TYPE_FULL_OUTFIT ? MODULAR_SLOT_FULL_OUTFIT : item->slot; }
static bool Wardrobe_IsOccupied(uint32_t mask, int slot)
{ return slot >= 0 && slot < 32 && slot != MODULAR_SLOT_FULL_OUTFIT && (mask & (UINT32_C(1) << slot)) != 0; }
static int Wardrobe_CollectionCount(const PlayerWardrobe *pw)
{ return pw->unlockedCount < 0 || pw->unlockedCount > WARDROBE_MAX_COLLECTION ? 0 : pw->unlockedCount; }


static void RegisterDefaultItems(void)
{
    static const WardrobeCatalogItem items[] = {
        {.id = "male_body",
         .name = "Thân Thể Thiếu Hiệp",
         .description = "Thân thể thiếu hiệp sơ nhập giang hồ, vóc dáng cân đối, khí huyết dồi dào, thân pháp nhanh nhẹn.",
         .source = "Mặc định nhân vật khởi đầu",
         .slot = MODULAR_SLOT_BASE_BODY,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_NONE,
         .rarity = WARDROBE_RARITY_COMMON,
         .unlockType = UNLOCK_TYPE_DEFAULT,
         .unlockHint = "Khởi đầu giang hồ",
         .stats = {100.0f, 50.0f, 1.0f, 0.0f, 0.0f, 0.0f, "Căn cơ võ học sơ khai, kinh mạch thông suốt"},
         .isSkinned = true,
         .modelPath = "assets/characters/bodies/male_body.glb",
         .uiColor = {235, 196, 166, 255}},
        {.id = "human_male_base",
         .name = "Võ Giả Kim Thân",
         .description = "Thân thể tôi luyện qua Kim Chung Tráo, da đồng xương sắt, tráng kiện uy dũng, định lực phi phàm.",
         .source = "Căn cơ võ học võ giả",
         .slot = MODULAR_SLOT_BASE_BODY,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_METAL,
         .rarity = WARDROBE_RARITY_COMMON,
         .unlockType = UNLOCK_TYPE_ACHIEVEMENT,
         .unlockHint = "Luyện thành Kim Chung Tráo tầng thứ 5",
         .stats = {160.0f, 60.0f, 0.98f, 0.05f, 0.12f, 0.0f, "Kim Chung Hộ Thể: Giảm 12% sát thương ngoại lực phải chịu"},
         .isSkinned = true,
         .modelPath = "assets/characters/bodies/human_male_base.glb",
         .uiColor = {220, 200, 180, 255}},
        {.id = "male_body_v5",
         .name = "Thân Thể Nam Võ Hiệp V5",
         .description = "Hình thể nam võ hiệp điêu khắc giải phẫu chuẩn tỷ lệ 1.80m, khung xương Mixamo 20 khớp T-Pose.",
         .source = "Mặc định nhân vật khởi đầu",
         .slot = MODULAR_SLOT_BASE_BODY,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_NONE,
         .rarity = WARDROBE_RARITY_RARE,
         .unlockType = UNLOCK_TYPE_DEFAULT,
         .unlockHint = "Khởi đầu giang hồ",
         .stats = {120.0f, 60.0f, 1.0f, 0.02f, 0.02f, 0.0f, "Cân Cốt Tinh Kiện: Hình thể cân đối, tương thích trọn vẹn ngoại trang"},
         .isSkinned = true,
         .modelPath = "assets/characters/bodies/male_body_v5.glb",
         .uiColor = {228, 186, 156, 255}},
        {.id = "ao_giao_linh",
         .name = "Áo Giao Lĩnh Lam Y",
         .description = "Trang phục truyền thống giao lĩnh thêu viền mây vàng, chất lụa xanh thẫm thoát tục như mây khói non xa.",
         .source = "Túi đồ sơ nhập giang hồ",
         .slot = MODULAR_SLOT_TORSO,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_WATER,
         .rarity = WARDROBE_RARITY_UNCOMMON,
         .unlockType = UNLOCK_TYPE_DEFAULT,
         .unlockHint = "Mặc định có sẵn",
         .stats = {40.0f, 30.0f, 1.02f, 0.08f, 0.06f, 0.10f, "Lưu Thủy Du Thân: Tăng 10% tốc độ hồi phục chân khí"},
         .isSkinned = true,
         .modelPath = "assets/characters/equipment/torso/ao_giao_linh.glb",
         .uiColor = {45, 90, 140, 255}},
        {.id = "ao_tien_hiep",
         .name = "Áo Tiên Hiệp Bạch Vân",
         .description = "Áo giao lĩnh hai lớp màu bạch vân phối lam xám, thêu họa tiết mây nước thanh thoát, đai lưng ngọc bích.",
         .source = "Túi đồ sơ nhập giang hồ",
         .slot = MODULAR_SLOT_TORSO,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_WATER,
         .rarity = WARDROBE_RARITY_RARE,
         .unlockType = UNLOCK_TYPE_DEFAULT,
         .unlockHint = "Mặc định có sẵn",
         .stats = {55.0f, 45.0f, 1.03f, 0.10f, 0.08f, 0.12f, "Bạch Vân Phiêu Diêu: Tăng 12% tốc độ hồi phục chân khí"},
         .isSkinned = true,
         .modelPath = "assets/characters/equipment/torso/ao_tien_hiep.glb",
         .uiColor = {232, 230, 224, 255}},
        {.id = "quan_wuxia",
         .name = "Quần Võ Hiệp Huyền Sắc",
         .description = "Quần thụng xà cạp đen bó gọn ống chân, co giãn nhẹ nhàng, thuận tiện cho khinh công và cước pháp.",
         .source = "Túi đồ sơ nhập giang hồ",
         .slot = MODULAR_SLOT_LEGS,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_NONE,
         .rarity = WARDROBE_RARITY_COMMON,
         .unlockType = UNLOCK_TYPE_DEFAULT,
         .unlockHint = "Mặc định có sẵn",
         .stats = {25.0f, 10.0f, 1.03f, 0.0f, 0.03f, 0.0f, "Khinh Thân Cước: Tăng 3% tốc độ di chuyển chạy nhảy"},
         .isSkinned = true,
         .modelPath = "assets/characters/equipment/legs/quan_wuxia.glb",
         .uiColor = {30, 32, 40, 255}},
        {.id = "chien_hai_van_du",
         .name = "Chiến Hài Vân Du",
         .description = "Đôi giày da mềm khâu chỉ vàng vân mây, đệm lót êm ái hỗ trợ bộ pháp linh động như ngọn gió nhẹ.",
         .source = "Túi đồ sơ nhập giang hồ",
         .slot = MODULAR_SLOT_BOOTS,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_WOOD,
         .rarity = WARDROBE_RARITY_UNCOMMON,
         .unlockType = UNLOCK_TYPE_DEFAULT,
         .unlockHint = "Mặc định có sẵn",
         .stats = {20.0f, 15.0f, 1.05f, 0.04f, 0.04f, 0.05f, "Đạp Tuyết Vô Ngân: Giảm 15% thể lực tiêu hao khi khinh công"},
         .isSkinned = true,
         .modelPath = "",
         .uiColor = {90, 70, 50, 255}},
        {.id = "ho_uyen_hac_thiet",
         .name = "Hộ Uyển Hắc Thiết",
         .description = "Bao tay thép đen tôi qua hàn tuyền, hộ vệ cổ tay vững chãi khi tung chưởng hay phát kình.",
         .source = "Tìm thấy tại Hầm Mỏ Thép Đen",
         .slot = MODULAR_SLOT_BRACERS,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_METAL,
         .rarity = WARDROBE_RARITY_UNCOMMON,
         .unlockType = UNLOCK_TYPE_EXPLORATION,
         .unlockHint = "Thu thập rương báu tại Hầm Mỏ Thép Đen",
         .stats = {30.0f, 10.0f, 1.0f, 0.06f, 0.08f, 0.0f, "Kình Lực Cương Mãnh: Tăng 10% uy lực thế đánh Quyền Cước"},
         .isSkinned = true,
         .modelPath = "",
         .uiColor = {80, 85, 95, 255}},
        {.id = "non_la_hiep_khach",
         .name = "Nón Lá Lãng Khách",
         .description = "Nón lá tre đan mộc mạc che khuất nửa khuôn mặt, phong trần lãng tử ngao du bốn bể sơn hà.",
         .source = "Nhặt tại bờ cát sông Sông Quao",
         .slot = MODULAR_SLOT_HEADGEAR,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_WOOD,
         .rarity = WARDROBE_RARITY_UNCOMMON,
         .unlockType = UNLOCK_TYPE_EXPLORATION,
         .unlockHint = "Khám phá ven bờ cát sông Sông Quao",
         .stats = {20.0f, 20.0f, 1.02f, 0.05f, 0.05f, 0.08f, "Phong Trần Ẩn Dật: Giảm 20% tầm phát hiện của kẻ địch"},
         .isSkinned = false,
         .boneSocket = "mixamorig:Head",
         .socketOffsetPos = {0.0f, 0.04f, 0.0f},
         .socketOffsetRot = {-4.0f, 0.0f, 0.0f},
         .modelPath = "assets/characters/equipment/headgear/non_la_hiep_khach.glb",
         .uiColor = {210, 180, 120, 255}},
        {.id = "khan_che_mat_da_hanh",
         .name = "Khăn Che Mặt Dạ Hành",
         .description = "Khăn lụa đen che kín nửa dưới khuôn mặt, thấm đượm hàn sương bóng đêm, thích hợp hành sự bí mật.",
         .source = "Tìm thấy trong rương Hắc Phong Trại",
         .slot = MODULAR_SLOT_MASK,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_WATER,
         .rarity = WARDROBE_RARITY_RARE,
         .unlockType = UNLOCK_TYPE_EXPLORATION,
         .unlockHint = "Đột nhập và mở rương bí mật tại Hắc Phong Trại",
         .stats = {25.0f, 35.0f, 1.04f, 0.06f, 0.06f, 0.12f, "Bóng Đêm Ẩn Tích: Tăng 15% sát thương chí mạng khi đánh lén"},
         .isSkinned = false,
         .boneSocket = "mixamorig:Head",
         .socketOffsetPos = {0.0f, -0.02f, 0.08f},
         .socketOffsetRot = {0.0f, 0.0f, 0.0f},
         .modelPath = "",
         .uiColor = {35, 40, 52, 255}},
        {.id = "ngoc_boi_thanh_long",
         .name = "Thanh Long Ngọc Bội",
         .description = "Miếng ngọc bội chạm khắc rồng xanh cuộn mây, tỏa ra linh khí thanh mát dưỡng tâm an thần.",
         .source = "Kỳ trân nhặt tại hốc Cổ Thụ Ngàn Năm",
         .slot = MODULAR_SLOT_WAIST,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_WOOD,
         .rarity = WARDROBE_RARITY_RARE,
         .unlockType = UNLOCK_TYPE_EXPLORATION,
         .unlockHint = "Trèo lên ngọn Cổ Thụ Ngàn Năm tìm linh ngọc",
         .stats = {40.0f, 60.0f, 1.0f, 0.10f, 0.08f, 0.25f, "Linh Mộc Dưỡng Tâm: Hồi phục 2.5 chân khí mỗi giây trong Thiền Định"},
         .isSkinned = false,
         .boneSocket = "mixamorig:Spine",
         .socketOffsetPos = {0.14f, 0.02f, 0.08f},
         .socketOffsetRot = {0.0f, 0.0f, 0.0f},
         .modelPath = "",
         .uiColor = {60, 180, 110, 255}},
        {.id = "kiem_thuan_thien",
         .name = "Thuận Thiên Kiếm",
         .description = "Thanh kiếm cổ khắc chân thư Thuận Thiên, chuôi khảm hoàng ngọc, lưỡi thép ánh lam chém sắt như chém bùn.",
         .source = "Bảo vật gia truyền Lạc Long Vương",
         .slot = MODULAR_SLOT_WEAPON_R,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_METAL,
         .rarity = WARDROBE_RARITY_LEGENDARY,
         .unlockType = UNLOCK_TYPE_ACHIEVEMENT,
         .unlockHint = "Hoàn thành Thử Thách Lạc Long và đoạt lấy thần kiếm",
         .stats = {80.0f, 50.0f, 1.05f, 0.25f, 0.15f, 0.05f, "Thuận Thiên Trảm: Khai mở bộ Kiếm Pháp, tăng 25% sát thương kiếm khí Kim"},
         .isSkinned = false,
         .boneSocket = "mixamorig:RightHand",
         .socketOffsetPos = {0.030f, -0.070f, -0.010f},
         .socketOffsetRot = {-4.0f, 4.0f, 0.0f},
         .modelPath = "assets/characters/equipment/weapons/kiem_thuan_thien.glb",
         .uiColor = {255, 215, 0, 255}},
        {.id = "vo_kiem_son_mai",
         .name = "Vỏ Kiếm Sơn Mài Đỏ",
         .description = "Vỏ kiếm gỗ quý phủ sơn mài đỏ thắm viền kim nhũ, đeo chéo sau lưng tôn vẻ hiệp khí thanh cao.",
         .source = "Phần thưởng hạ gục Boss Mộc Linh",
         .slot = MODULAR_SLOT_BACK,
         .itemType = ITEM_TYPE_MODULAR,
         .element = WARDROBE_ELEM_FIRE,
         .rarity = WARDROBE_RARITY_RARE,
         .unlockType = UNLOCK_TYPE_BOSS_DROP,
         .unlockHint = "Đánh bại Boss Mộc Linh tại Thần Mộc Sơn",
         .stats = {45.0f, 35.0f, 1.02f, 0.08f, 0.10f, 0.10f, "Bạt Kiếm Thuật: Tăng 20% tốc độ rút kiếm xuất chiêu đầu tiên"},
         .isSkinned = false,
         .boneSocket = "mixamorig:Spine2",
         .socketOffsetPos = {0.02f, 0.02f, -0.19f},
         .socketOffsetRot = {-6.0f, 8.0f, -36.0f},
         .modelPath = "assets/characters/equipment/back/vo_kiem_son_mai.glb",
         .uiColor = {180, 40, 30, 255}},
        {.id = "truong_bao_ngan_long",
         .name = "Ngân Long Trường Bào",
         .description = "Bộ trường bào trắng bạc dệt vảy rồng kim loại, tà áo thướt tha phủ dài chấm gót, uy vũ lẫm liệt.",
         .source = "Rơi từ Hắc Diện Ma Quân",
         .slot = MODULAR_SLOT_FULL_OUTFIT,
         .itemType = ITEM_TYPE_FULL_OUTFIT,
         .occupiedSlots = MODULAR_OCCUPIED_OUTFIT,
         .hideBaseBody = false,
         .element = WARDROBE_ELEM_METAL,
         .rarity = WARDROBE_RARITY_EPIC,
         .unlockType = UNLOCK_TYPE_BOSS_DROP,
         .unlockHint = "Hạ gục Boss Hắc Diện Ma Quân tại Ma Thần Đàn",
         .stats = {150.0f, 90.0f, 1.08f, 0.18f, 0.16f, 0.15f, "Ngân Long Hộ Thể: Kích hoạt khiên hộ thể chống 1 lần choáng khi trúng đòn"},
         .isSkinned = true,
         .modelPath = "assets/characters/equipment/torso/ao_giao_linh.glb",
         .uiColor = {225, 230, 245, 255}},
        {.id = "dao_bao_thai_cuc",
         .name = "Thái Cực Đạo Bào",
         .description = "Đạo bào lụa âm dương đen trắng đan xen, khí tức lưu chuyển không dứt, dung hợp vạn vật quy về hư vô.",
         .source = "Lĩnh ngộ Thái Cực Quyền tại Tiên Vân Đỉnh",
         .slot = MODULAR_SLOT_FULL_OUTFIT,
         .itemType = ITEM_TYPE_FULL_OUTFIT,
         .occupiedSlots = MODULAR_OCCUPIED_OUTFIT,
         .hideBaseBody = false,
         .element = WARDROBE_ELEM_TAIJI,
         .rarity = WARDROBE_RARITY_LEGENDARY,
         .unlockType = UNLOCK_TYPE_ACHIEVEMENT,
         .unlockHint = "Đột phá Cảnh Giới Thái Cực và thông suốt kỳ kinh bát mạch",
         .stats = {220.0f, 160.0f, 1.12f, 0.22f, 0.22f, 0.30f, "Thái Cực Quy Nhất: Hóa giải 25% sát thương tương khắc từ mọi hệ Ngũ Hành"},
         .isSkinned = true,
         .modelPath = "assets/characters/equipment/torso/ao_giao_linh.glb",
         .uiColor = {245, 245, 255, 255}}};

    int count = (int)(sizeof(items) / sizeof(items[0]));
    for (int i = 0; i < count; i++)
    {
        Wardrobe_RegisterItem(&items[i]);
    }
}

void Wardrobe_InitCatalog(void)
{
    if (s_catalogInitialized)
        return;
    s_catalogCount = 0;
    memset(s_catalog, 0, sizeof(s_catalog));
    memset(s_idIndex, 0, sizeof(s_idIndex));
    s_catalogInitialized = true;

    RegisterDefaultItems();
    Wardrobe_LoadCatalogFromFile("assets/characters/item_catalog.json");
    Wardrobe_ScanEquipmentFolders("assets/characters/equipment");
    TraceLog(LOG_INFO, "WARDROBE: Catalog initialized with %d items.", s_catalogCount);
}

// -----------------------------------------------------------------------------
// Equipment folder auto-discovery
// -----------------------------------------------------------------------------
static ModularSlot Wardrobe_SlotFromFolderName(const char *folder)
{
    if (!folder)
        return (ModularSlot)-1;
    if (strcmp(folder, "torso") == 0)
        return MODULAR_SLOT_TORSO;
    if (strcmp(folder, "legs") == 0)
        return MODULAR_SLOT_LEGS;
    if (strcmp(folder, "boots") == 0)
        return MODULAR_SLOT_BOOTS;
    if (strcmp(folder, "bracers") == 0)
        return MODULAR_SLOT_BRACERS;
    if (strcmp(folder, "headgear") == 0)
        return MODULAR_SLOT_HEADGEAR;
    if (strcmp(folder, "mask") == 0)
        return MODULAR_SLOT_MASK;
    if (strcmp(folder, "hair") == 0)
        return MODULAR_SLOT_HAIR;
    if (strcmp(folder, "eyebrows") == 0 || strcmp(folder, "brows") == 0)
        return MODULAR_SLOT_EYEBROWS;
    if (strcmp(folder, "beard") == 0 || strcmp(folder, "facial_hair") == 0)
        return MODULAR_SLOT_BEARD;
    if (strcmp(folder, "waist") == 0)
        return MODULAR_SLOT_WAIST;
    if (strcmp(folder, "back") == 0)
        return MODULAR_SLOT_BACK;
    if (strcmp(folder, "weapon") == 0 || strcmp(folder, "weapons") == 0)
        return MODULAR_SLOT_WEAPON_R;
    if (strcmp(folder, "weapon_l") == 0)
        return MODULAR_SLOT_WEAPON_L;
    if (strcmp(folder, "full_outfit") == 0)
        return MODULAR_SLOT_FULL_OUTFIT;
    if (strcmp(folder, "bodies") == 0 || strcmp(folder, "base_body") == 0)
        return MODULAR_SLOT_BASE_BODY;
    return (ModularSlot)-1;
}

static bool Wardrobe_FolderIsSkinned(ModularSlot slot)
{
    return (slot == MODULAR_SLOT_TORSO || slot == MODULAR_SLOT_LEGS || slot == MODULAR_SLOT_BOOTS ||
            slot == MODULAR_SLOT_BRACERS || slot == MODULAR_SLOT_FULL_OUTFIT || slot == MODULAR_SLOT_BASE_BODY ||
            slot == MODULAR_SLOT_HAIR || slot == MODULAR_SLOT_EYEBROWS || slot == MODULAR_SLOT_BEARD);
}

static const char *Wardrobe_DefaultSocket(ModularSlot slot)
{
    switch (slot)
    {
    case MODULAR_SLOT_WEAPON_R:
        return "mixamorig:RightHand";
    case MODULAR_SLOT_WEAPON_L:
        return "mixamorig:LeftHand";
    case MODULAR_SLOT_HEADGEAR:
    case MODULAR_SLOT_MASK:
    case MODULAR_SLOT_HAIR:
    case MODULAR_SLOT_EYEBROWS:
    case MODULAR_SLOT_BEARD:
        return "mixamorig:Head";
    case MODULAR_SLOT_WAIST:
        return "mixamorig:Spine";
    case MODULAR_SLOT_BACK:
        return "mixamorig:Spine2";
    default:
        return "";
    }
}

static void Wardrobe_AutoDisplayName(const char *stem, char *out, int maxLen)
{
    int oi = 0;
    bool capitalize = true;
    for (int i = 0; stem[i] != '\0' && oi < maxLen - 1; i++)
    {
        char c = stem[i];
        if (c == '_' || c == '-')
        {
            out[oi++] = ' ';
            capitalize = true;
        }
        else
        {
            out[oi++] = capitalize ? (char)toupper((unsigned char)c) : c;
            capitalize = false;
        }
    }
    out[oi] = '\0';
}

static Color Wardrobe_AutoColor(const char *id)
{
    unsigned int h = 2166136261u;
    for (int i = 0; id[i] != '\0'; i++)
    {
        h = (h ^ (unsigned char)id[i]) * 16777619u;
    }
    unsigned char r = (unsigned char)(90 + (h & 0x5F));
    unsigned char g = (unsigned char)(90 + ((h >> 8) & 0x5F));
    unsigned char b = (unsigned char)(90 + ((h >> 16) & 0x5F));
    return (Color){r, g, b, 255};
}

static char Wardrobe_PathChar(char c) { return c=='\\' ? '/' : c; }
static bool Wardrobe_PathEqual(const char *a,const char *b)
{
    while(*a && *b && Wardrobe_PathChar(*a)==Wardrobe_PathChar(*b)) { ++a; ++b; }
    return !*a && !*b;
}
bool Wardrobe_HasModelPath(const char *modelPath)
{
    if(!modelPath || !*modelPath) return false;
    for(int i=0;i<s_catalogCount;++i)
        if(Wardrobe_PathEqual(s_catalog[i].modelPath,modelPath)) return true;
    return false;
}

// Extracts the immediate subdirectory name beneath `equipmentRoot` (supports '/' and '\').
static bool ExtractSlotSubfolder(const char *path, const char *equipmentRoot, char *outFolder, int maxLen)
{
    if (!path || !equipmentRoot || !outFolder || maxLen <= 1)
        return false;
    size_t rootLen = strlen(equipmentRoot);
    while (rootLen > 0 && (equipmentRoot[rootLen - 1] == '/' || equipmentRoot[rootLen - 1] == '\\'))
    {
        rootLen--;
    }

    const char *sub = NULL;
    size_t matched=0;
    while(matched<rootLen && path[matched] && Wardrobe_PathChar(path[matched])==Wardrobe_PathChar(equipmentRoot[matched])) ++matched;
    if (matched == rootLen &&
        (path[rootLen] == '/' || path[rootLen] == '\\'))
    {
        sub = path + rootLen + 1;
    }
    else
    {
        const char *tag = strstr(path, "equipment");
        if (tag && (tag == path || Wardrobe_PathChar(tag[-1]) == '/') && Wardrobe_PathChar(tag[9]) == '/')
            sub = tag + 10;
    }
    if (!sub)
        return false;

    int n = 0;
    while (sub[n] != '\0' && sub[n] != '/' && sub[n] != '\\' && n < maxLen - 1)
    {
        outFolder[n] = (char)tolower((unsigned char)sub[n]);
        n++;
    }
    outFolder[n] = '\0';
    return (n > 0 && (sub[n] == '/' || sub[n] == '\\'));
}

int Wardrobe_ScanEquipmentFolders(const char *equipmentRoot)
{
    if (!equipmentRoot || !*equipmentRoot || !DirectoryExists(equipmentRoot) || s_catalogCount >= WARDROBE_MAX_CATALOG_ITEMS)
        return 0;

    FilePathList files = LoadDirectoryFilesEx(equipmentRoot, NULL, true);
    if (files.count <= 0)
    {
        UnloadDirectoryFiles(files);
        return 0;
    }

    int added = 0;
    for (unsigned int i = 0; files.paths && i < files.count && s_catalogCount < WARDROBE_MAX_CATALOG_ITEMS; i++)
    {
        const char *path = files.paths[i];
        if (!path || !IsFileExtension(path, ".glb"))
            continue;
        if (Wardrobe_HasModelPath(path))
            continue;

        char folder[32];
        if (!ExtractSlotSubfolder(path, equipmentRoot, folder, sizeof(folder)))
            continue;

        ModularSlot slot = Wardrobe_SlotFromFolderName(folder);
        if ((int)slot < 0)
        {
            TraceLog(LOG_WARNING, "WARDROBE: Ignoring '%s' (unknown equipment folder '%s')", path, folder);
            continue;
        }

        const char *stem = GetFileNameWithoutExt(path);
        if (!Wardrobe_ValidId(stem))
            continue;
        if (Wardrobe_GetCatalogItem(stem) != NULL)
            continue;

        WardrobeCatalogItem item = {0};
        if (strlen(path) >= sizeof(item.modelPath)) continue;
        strncpy(item.id, stem, sizeof(item.id) - 1);
        Wardrobe_AutoDisplayName(stem, item.name, sizeof(item.name));
        snprintf(item.description, sizeof(item.description),
                 "Trang bị tự động nhận diện từ %s/%s. Chỉ số sẽ được cân bằng khi có bản thiết kế chính thức.",
                 folder, GetFileName(path));
        snprintf(item.source, sizeof(item.source), "Tự động nhận diện: %s", folder);
        item.slot = slot;
        item.itemType = (slot == MODULAR_SLOT_FULL_OUTFIT) ? ITEM_TYPE_FULL_OUTFIT : ITEM_TYPE_MODULAR;
        item.occupiedSlots = (slot == MODULAR_SLOT_FULL_OUTFIT) ? MODULAR_OCCUPIED_OUTFIT : 0;
        item.element = WARDROBE_ELEM_NONE;
        item.rarity = WARDROBE_RARITY_COMMON;
        item.unlockType = UNLOCK_TYPE_DEFAULT;
        strncpy(item.unlockHint, "Tự động nhận diện", sizeof(item.unlockHint) - 1);
        item.stats.speedMultiplier = 1.0f;
        item.isSkinned = Wardrobe_FolderIsSkinned(slot);
        if (!item.isSkinned)
        {
            strncpy(item.boneSocket, Wardrobe_DefaultSocket(slot), sizeof(item.boneSocket) - 1);
        }
        strncpy(item.modelPath, path, sizeof(item.modelPath) - 1);
        item.uiColor = Wardrobe_AutoColor(item.id);

        if (Wardrobe_RegisterItem(&item))
        {
            added++;
            TraceLog(LOG_INFO, "WARDROBE: Auto-discovered '%s' -> slot %d (%s)", item.id, (int)slot, path);
        }
    }

    UnloadDirectoryFiles(files);
    if (added > 0)
        TraceLog(LOG_INFO, "WARDROBE: %d new item(s) auto-discovered in %s", added, equipmentRoot);
    return added;
}

void Wardrobe_ShutdownCatalog(void)
{
    s_catalogCount = 0;
    memset(s_catalog, 0, sizeof(s_catalog));
    memset(s_idIndex, 0, sizeof(s_idIndex));
    s_catalogInitialized = false;
    TraceLog(LOG_INFO, "WARDROBE: Catalog shutdown.");
}

static ModularSlot ParseSlotName(const char *name)
{
    if (!name)
        return (ModularSlot)-1;
    if (strcmp(name, "base_body") == 0)
        return MODULAR_SLOT_BASE_BODY;
    if (strcmp(name, "hair") == 0)
        return MODULAR_SLOT_HAIR;
    if (strcmp(name, "eyebrows") == 0)
        return MODULAR_SLOT_EYEBROWS;
    if (strcmp(name, "beard") == 0)
        return MODULAR_SLOT_BEARD;
    if (strcmp(name, "headgear") == 0)
        return MODULAR_SLOT_HEADGEAR;
    if (strcmp(name, "mask") == 0)
        return MODULAR_SLOT_MASK;
    if (strcmp(name, "torso") == 0)
        return MODULAR_SLOT_TORSO;
    if (strcmp(name, "legs") == 0)
        return MODULAR_SLOT_LEGS;
    if (strcmp(name, "boots") == 0)
        return MODULAR_SLOT_BOOTS;
    if (strcmp(name, "bracers") == 0)
        return MODULAR_SLOT_BRACERS;
    if (strcmp(name, "waist") == 0)
        return MODULAR_SLOT_WAIST;
    if (strcmp(name, "back") == 0)
        return MODULAR_SLOT_BACK;
    if (strcmp(name, "weapon_r") == 0)
        return MODULAR_SLOT_WEAPON_R;
    if (strcmp(name, "weapon_l") == 0)
        return MODULAR_SLOT_WEAPON_L;
    if (strcmp(name, "full_outfit") == 0)
        return MODULAR_SLOT_FULL_OUTFIT;
    return (ModularSlot)-1;
}

static WardrobeElement ParseElementName(const char *name)
{
    if (!name)
        return WARDROBE_ELEM_NONE;
    if (strcmp(name, "metal") == 0 || strcmp(name, "kim") == 0)
        return WARDROBE_ELEM_METAL;
    if (strcmp(name, "wood") == 0 || strcmp(name, "moc") == 0)
        return WARDROBE_ELEM_WOOD;
    if (strcmp(name, "water") == 0 || strcmp(name, "thuy") == 0)
        return WARDROBE_ELEM_WATER;
    if (strcmp(name, "fire") == 0 || strcmp(name, "hoa") == 0)
        return WARDROBE_ELEM_FIRE;
    if (strcmp(name, "earth") == 0 || strcmp(name, "tho") == 0)
        return WARDROBE_ELEM_EARTH;
    if (strcmp(name, "taiji") == 0 || strcmp(name, "thai_cuc") == 0)
        return WARDROBE_ELEM_TAIJI;
    return WARDROBE_ELEM_NONE;
}

static WardrobeRarity ParseRarityName(const char *name)
{
    if (!name)
        return WARDROBE_RARITY_COMMON;
    if (strcmp(name, "uncommon") == 0)
        return WARDROBE_RARITY_UNCOMMON;
    if (strcmp(name, "rare") == 0)
        return WARDROBE_RARITY_RARE;
    if (strcmp(name, "epic") == 0)
        return WARDROBE_RARITY_EPIC;
    if (strcmp(name, "legendary") == 0)
        return WARDROBE_RARITY_LEGENDARY;
    return WARDROBE_RARITY_COMMON;
}

static WardrobeUnlockType ParseUnlockType(const char *name)
{
    if (!name)
        return UNLOCK_TYPE_DEFAULT;
    if (strcmp(name, "exploration") == 0)
        return UNLOCK_TYPE_EXPLORATION;
    if (strcmp(name, "boss_drop") == 0)
        return UNLOCK_TYPE_BOSS_DROP;
    if (strcmp(name, "crafting") == 0)
        return UNLOCK_TYPE_CRAFTING;
    if (strcmp(name, "achievement") == 0)
        return UNLOCK_TYPE_ACHIEVEMENT;
    return UNLOCK_TYPE_DEFAULT;
}

// Small bounded JSON reader. Values are spans into the original file; no mutation,
// fixed-size object copies or substring searches through unrelated fields.
typedef struct { const char *begin, *end; } WardJson;
static const char *JsonWs(const char *p) { while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p; return p; }
static int JsonHex(char c) { if (c >= '0' && c <= '9') return c-'0'; if (c >= 'a' && c <= 'f') return c-'a'+10; if (c >= 'A' && c <= 'F') return c-'A'+10; return -1; }
static bool JsonCodeUnit(const char **p, unsigned *u)
{
    *u = 0;
    for (int i=0; i<4; ++i) { int h=JsonHex(**p); if (h<0) return false; *u=(*u<<4)|(unsigned)h; ++*p; }
    return true;
}
static const char *JsonString(const char *p, char *out, size_t cap)
{
    if (*p++ != '"') return NULL;
    size_t n=0; bool fits=true;
    while (*p && *p != '"') {
        unsigned char bytes[4]; size_t count=1; unsigned c=(unsigned char)*p++;
        if (c<32) return NULL;
        if (c=='\\') {
            c=(unsigned char)*p; if (!c) return NULL; ++p;
            switch(c) {
            case '"': case '\\': case '/': break;
            case 'b': c=8; break; case 'f': c=12; break; case 'n': c=10; break; case 'r': c=13; break; case 't': c=9; break;
            case 'u': {
                if (!JsonCodeUnit(&p,&c)) return NULL;
                if (c>=0xd800 && c<=0xdbff) {
                    if (*p!='\\' || p[1]!='u') return NULL;
                    p+=2; unsigned low; if (!JsonCodeUnit(&p,&low) || low<0xdc00 || low>0xdfff) return NULL;
                    c=0x10000+((c-0xd800)<<10)+(low-0xdc00);
                } else if (c>=0xdc00 && c<=0xdfff) return NULL;
                if (c==0 && out) fits=false; // C strings cannot represent embedded NUL.
                if(c>=0x10000) { bytes[0]=0xf0|(c>>18); bytes[1]=0x80|((c>>12)&63); bytes[2]=0x80|((c>>6)&63); bytes[3]=0x80|(c&63); count=4; }
                else if(c>=0x800) { bytes[0]=0xe0|(c>>12); bytes[1]=0x80|((c>>6)&63); bytes[2]=0x80|(c&63); count=3; }
                else if(c>=0x80) { bytes[0]=0xc0|(c>>6); bytes[1]=0x80|(c&63); count=2; }
                break;
            }
            default: return NULL;
            }
        }
        if(count==1) bytes[0]=(unsigned char)c;
        if(out && fits) { if(n>=cap || count>=cap-n) fits=false; else { memcpy(out+n,bytes,count); n+=count; } }
    }
    if(*p!='"') return NULL;
    if(out) { if(!fits || n>=cap) return NULL; out[n]='\0'; }
    return p+1;
}
static bool JsonDigit(char c) { return c>='0' && c<='9'; }
static const char *JsonNumber(const char *p)
{
    if(*p=='-') ++p;
    if(*p=='0') ++p;
    else { if(*p<'1'||*p>'9') return NULL; do { ++p; } while(JsonDigit(*p)); }
    if(*p=='.') { ++p; if(!JsonDigit(*p)) return NULL; do { ++p; } while(JsonDigit(*p)); }
    if(*p=='e'||*p=='E') { ++p; if(*p=='+'||*p=='-') ++p; if(!JsonDigit(*p)) return NULL; do { ++p; } while(JsonDigit(*p)); }
    return p;
}
static const char *JsonSkip(const char *p, unsigned depth)
{
    if(depth>64) return NULL;
    p=JsonWs(p);
    if(*p=='"') return JsonString(p,NULL,0);
    if(*p=='{' || *p=='[') {
        bool object=*p=='{'; char close=object?'}':']'; p=JsonWs(p+1);
        if(*p==close) return p+1;
        for(;;) {
            if(object) { p=JsonString(p,NULL,0); if(!p) return NULL; p=JsonWs(p); if(*p!=':') return NULL; ++p; }
            p=JsonSkip(p,depth+1); if(!p) return NULL; p=JsonWs(p);
            if(*p==close) return p+1;
            if(*p!=',') return NULL;
            p=JsonWs(p+1);
        }
    }
    if(strncmp(p,"true",4)==0 || strncmp(p,"null",4)==0) return p+4;
    if(strncmp(p,"false",5)==0) return p+5;
    return JsonNumber(p);
}
static bool JsonRoot(const char *text, WardJson *v)
{
    if(!text) return false;
    // Optional UTF-8 BOM.
    if(strncmp(text,"\xef\xbb\xbf",3)==0) text+=3;
    v->begin=JsonWs(text); v->end=JsonSkip(v->begin,0);
    return v->end && *JsonWs(v->end)=='\0';
}
static WardJson JsonField(WardJson obj, const char *key)
{
    if(!obj.begin || *obj.begin!='{') return (WardJson){0};
    const char *p=JsonWs(obj.begin+1);
    while(p<obj.end && *p!='}') {
        char name[64]; const char *after=JsonString(p,NULL,0);
        if(!after) break;
        bool match=JsonString(p,name,sizeof(name)) && strcmp(name,key)==0;
        p=JsonWs(JsonWs(after)+1); const char *end=JsonSkip(p,0); if(!end) break;
        if(match) return (WardJson){p,end};
        p=JsonWs(end); if(*p!=',') break; p=JsonWs(p+1);
    }
    return (WardJson){0};
}
static bool JsonReadString(WardJson v, char *out, size_t cap)
{
    if(!v.begin || *v.begin!='"' || !cap) return false;
    // Validate size first without altering caller's value on failure.
    char local[512];
    char *tmp=cap<=sizeof(local)?local:malloc(cap); if(!tmp) return false;
    bool ok=JsonString(v.begin,tmp,cap)==v.end;
    if(ok) memcpy(out,tmp,strlen(tmp)+1);
    if(tmp!=local) free(tmp);
    return ok;
}
static bool ParseJsonStringVal(WardJson obj,const char *key,char *out,size_t cap) { return JsonReadString(JsonField(obj,key),out,cap); }
static bool ParseJsonBoolVal(WardJson obj,const char *key,bool fallback)
{
    WardJson v=JsonField(obj,key); if(!v.begin) return fallback;
    if(*v.begin=='t') return true;
    if(*v.begin=='f') return false;
    return fallback;
}
static bool JsonFloat(WardJson v,float *out)
{
    if(!v.begin || (*v.begin!='-' && !JsonDigit(*v.begin))) return false;
    char *end; float n=strtof(v.begin,&end);
    if(end!=v.end || !isfinite(n)) return false;
    *out=n; return true;
}
static float ParseJsonFloatVal(WardJson obj,const char *key,float fallback)
{ float n; return JsonFloat(JsonField(obj,key),&n)?n:fallback; }
static bool JsonNext(WardJson array,const char **cursor,WardJson *v)
{
    if(!array.begin || *array.begin!='[') return false;
    const char *p=JsonWs(*cursor ? *cursor : array.begin+1);
    if(*p==']') return false;
    const char *end=JsonSkip(p,0); if(!end || end>array.end) return false;
    *v=(WardJson){p,end}; p=JsonWs(end); *cursor=(*p==',')?p+1:p; return true;
}
static int JsonFloatArray(WardJson arr,float *values,int max)
{
    const char *p=NULL; WardJson v; int count=0;
    while(JsonNext(arr,&p,&v)) { if(count>=max || !JsonFloat(v,&values[count])) return -1; ++count; }
    return count;
}
static Vector3 ParseJsonVec3Val(WardJson obj,const char *key,Vector3 fallback)
{ float v[3]; return JsonFloatArray(JsonField(obj,key),v,3)==3?(Vector3){v[0],v[1],v[2]}:fallback; }
static Color ParseJsonColorVal(WardJson obj,const char *key,Color fallback)
{
    float v[4]={255,255,255,255}; int n=JsonFloatArray(JsonField(obj,key),v,4);
    if(n!=3 && n!=4) return fallback;
    for(int i=0;i<4;++i) v[i]=fminf(255.0f,fmaxf(0.0f,v[i]));
    return (Color){(unsigned char)v[0],(unsigned char)v[1],(unsigned char)v[2],(unsigned char)v[3]};
}

static bool Wardrobe_LoadItemObject(WardJson obj)
{
        char idBuf[WARDROBE_ID_MAX_LEN] = {0};
        if (!ParseJsonStringVal(obj, "id", idBuf, sizeof(idBuf)) || !Wardrobe_ValidId(idBuf)) return false;

        WardrobeCatalogItem item = {0};
        const WardrobeCatalogItem *existing = (idBuf[0] != '\0') ? Wardrobe_GetCatalogItem(idBuf) : NULL;
        if (existing)
        {
            item = *existing;
        }
        else
        {
            item.itemType = ITEM_TYPE_MODULAR;
            item.stats.speedMultiplier = 1.0f;
            item.uiColor = WHITE;
        }

        if (idBuf[0] != '\0')
        {
            strncpy(item.id, idBuf, sizeof(item.id) - 1);
            item.id[sizeof(item.id) - 1] = '\0';
        }
        ParseJsonStringVal(obj, "name", item.name, sizeof(item.name));
        ParseJsonStringVal(obj, "description", item.description, sizeof(item.description));
        ParseJsonStringVal(obj, "source", item.source, sizeof(item.source));

        char typeBuf[32] = "";
        if (ParseJsonStringVal(obj, "item_type", typeBuf, sizeof(typeBuf)))
        {
            if (strcmp(typeBuf, "full_outfit") == 0)
            {
                item.itemType = ITEM_TYPE_FULL_OUTFIT;
                item.occupiedSlots = MODULAR_OCCUPIED_OUTFIT;
            }
            else
            {
                item.itemType = ITEM_TYPE_MODULAR;
                item.occupiedSlots = 0;
            }
        }

        char unlockBuf[32] = "";
        if (ParseJsonStringVal(obj, "unlock_type", unlockBuf, sizeof(unlockBuf)))
        {
            item.unlockType = ParseUnlockType(unlockBuf);
        }
        ParseJsonStringVal(obj, "unlock_hint", item.unlockHint, sizeof(item.unlockHint));

        char slotBuf[32] = "";
        if (JsonField(obj, "slot").begin)
        {
            if (!ParseJsonStringVal(obj, "slot", slotBuf, sizeof(slotBuf))) return false;
            item.slot = ParseSlotName(slotBuf);
            if (!Wardrobe_ValidSlot(item.slot)) return false;
            if (item.slot == MODULAR_SLOT_FULL_OUTFIT)
            {
                item.itemType = ITEM_TYPE_FULL_OUTFIT;
                item.occupiedSlots = MODULAR_OCCUPIED_OUTFIT;
            }
        }

        char elemBuf[32] = "";
        if (ParseJsonStringVal(obj, "element", elemBuf, sizeof(elemBuf)))
        {
            item.element = ParseElementName(elemBuf);
        }

        char rarBuf[32] = "";
        if (ParseJsonStringVal(obj, "rarity", rarBuf, sizeof(rarBuf)))
        {
            item.rarity = ParseRarityName(rarBuf);
        }

        item.isSkinned = ParseJsonBoolVal(obj, "is_skinned", existing ? existing->isSkinned : Wardrobe_FolderIsSkinned(item.slot));
        item.hideBaseBody = ParseJsonBoolVal(obj, "hide_base_body", existing ? existing->hideBaseBody : false);

        if (!existing && !item.isSkinned) snprintf(item.boneSocket, sizeof(item.boneSocket), "%s", Wardrobe_DefaultSocket(item.slot));
        ParseJsonStringVal(obj, "bone_socket", item.boneSocket, sizeof(item.boneSocket));
        item.socketOffsetPos = ParseJsonVec3Val(obj, "socket_offset_pos", item.socketOffsetPos);
        item.socketOffsetRot = ParseJsonVec3Val(obj, "socket_offset_rot", item.socketOffsetRot);
        if (JsonField(obj, "model_path").begin && !ParseJsonStringVal(obj, "model_path", item.modelPath, sizeof(item.modelPath))) return false;
        item.uiColor = ParseJsonColorVal(obj, "ui_color", item.uiColor);

        WardJson statsBlock = JsonField(obj, "stats");
        if (statsBlock.begin && *statsBlock.begin == '{')
        {
            item.stats.bonusHealth = ParseJsonFloatVal(statsBlock, "bonus_health", item.stats.bonusHealth);
            item.stats.bonusMana = ParseJsonFloatVal(statsBlock, "bonus_mana", item.stats.bonusMana);
            item.stats.speedMultiplier = ParseJsonFloatVal(statsBlock, "speed_multiplier", item.stats.speedMultiplier);
            item.stats.elementalBonus = ParseJsonFloatVal(statsBlock, "elemental_bonus", item.stats.elementalBonus);
            item.stats.elementalResist = ParseJsonFloatVal(statsBlock, "elemental_resist", item.stats.elementalResist);
            item.stats.manaRegenBonus = ParseJsonFloatVal(statsBlock, "mana_regen_bonus", item.stats.manaRegenBonus);
            ParseJsonStringVal(statsBlock, "special_perk", item.stats.specialPerk, sizeof(item.stats.specialPerk));
        }

    return Wardrobe_RegisterItem(&item);
}

// Support the original array and object wrappers, but only direct item IDs.
static void Wardrobe_LoadItemTree(WardJson v, int *accepted, int *rejected)
{
    if (*v.begin == '{') {
        if (JsonField(v,"id").begin) {
            if (Wardrobe_LoadItemObject(v)) ++*accepted; else ++*rejected;
            return;
        }
        const char *p=JsonWs(v.begin+1);
        while (*p!='}') {
            p=JsonWs(JsonString(p,NULL,0)); p=JsonWs(p+1);
            const char *end=JsonSkip(p,0);
            if (*p=='{' || *p=='[') Wardrobe_LoadItemTree((WardJson){p,end},accepted,rejected);
            p=JsonWs(end); if (*p!=',') break; p=JsonWs(p+1);
        }
    } else if (*v.begin=='[') {
        const char *p=NULL; WardJson child;
        while(JsonNext(v,&p,&child)) Wardrobe_LoadItemTree(child,accepted,rejected);
    }
}
bool Wardrobe_LoadCatalogFromFile(const char *jsonPath)
{
    if (!jsonPath || !*jsonPath) return false;
    char *text=LoadFileText(jsonPath); if(!text) return false;
    WardJson root; int accepted=0,rejected=0;
    bool ok=JsonRoot(text,&root) && (*root.begin=='{' || *root.begin=='[');
    if(ok) Wardrobe_LoadItemTree(root,&accepted,&rejected);
    UnloadFileText(text);
    if(!ok || rejected) TraceLog(LOG_WARNING,"WARDROBE: Invalid catalog or entries (%d rejected): %s",rejected,jsonPath);
    return ok && rejected==0;
}

bool Wardrobe_RegisterItem(const WardrobeCatalogItem *item)
{
    if (!item || !Wardrobe_ValidId(item->id) || !Wardrobe_ValidSlot(item->slot)) return false;
    WardrobeCatalogItem value = *item;
    // Ensure external callers cannot publish unterminated string fields.
#define TERMINATE(field) value.field[sizeof(value.field)-1] = '\0'
    TERMINATE(name); TERMINATE(description); TERMINATE(source); TERMINATE(unlockHint);
    TERMINATE(boneSocket); TERMINATE(modelPath); TERMINATE(stats.specialPerk);
#undef TERMINATE
    if (value.slot==MODULAR_SLOT_FULL_OUTFIT || value.itemType==ITEM_TYPE_FULL_OUTFIT) {
        value.slot=MODULAR_SLOT_FULL_OUTFIT; value.itemType=ITEM_TYPE_FULL_OUTFIT;
    }
    if (!isfinite(value.stats.bonusHealth) || !isfinite(value.stats.bonusMana) ||
        !isfinite(value.stats.speedMultiplier) || !isfinite(value.stats.elementalBonus) ||
        !isfinite(value.stats.elementalResist) || !isfinite(value.stats.manaRegenBonus) ||
        !isfinite(value.socketOffsetPos.x) || !isfinite(value.socketOffsetPos.y) || !isfinite(value.socketOffsetPos.z) ||
        !isfinite(value.socketOffsetRot.x) || !isfinite(value.socketOffsetRot.y) || !isfinite(value.socketOffsetRot.z)) return false;
    size_t b=Wardrobe_IdBucket(value.id);
    if (s_idIndex[b]) { s_catalog[s_idIndex[b]-1]=value; return true; }
    if(s_catalogCount>=WARDROBE_MAX_CATALOG_ITEMS) return false;
    s_catalog[s_catalogCount]=value; s_idIndex[b]=++s_catalogCount;
    return true;
}
const WardrobeCatalogItem *Wardrobe_GetCatalogItem(const char *id)
{
    if(!Wardrobe_ValidId(id)) return NULL;
    int i=s_idIndex[Wardrobe_IdBucket(id)]; return i? &s_catalog[i-1]:NULL;
}

const WardrobeCatalogItem *Wardrobe_GetCatalogItemByIndex(int index)
{
    if (index >= 0 && index < s_catalogCount)
        return &s_catalog[index];
    return NULL;
}

int Wardrobe_GetCatalogCount(void)
{
    return s_catalogCount;
}

// -----------------------------------------------------------------------------
// Player Wardrobe & Customization Operations
// -----------------------------------------------------------------------------

void PlayerWardrobe_Init(PlayerWardrobe *pw, const char *playerId)
{
    if (!pw)
        return;
    memset(pw, 0, sizeof(PlayerWardrobe));
    strncpy(pw->playerId, playerId ? playerId : "Hero_1", sizeof(pw->playerId) - 1);

    Wardrobe_InitCatalog();

    PlayerWardrobe_UnlockItem(pw, "male_body");
    PlayerWardrobe_UnlockItem(pw, "male_body_v5");
    PlayerWardrobe_UnlockItem(pw, "ao_giao_linh");
    PlayerWardrobe_UnlockItem(pw, "ao_tien_hiep");
    PlayerWardrobe_UnlockItem(pw, "quan_wuxia");
    PlayerWardrobe_UnlockItem(pw, "chien_hai_van_du");

    PlayerWardrobe_Equip(pw, "male_body_v5");
    PlayerWardrobe_Equip(pw, "ao_giao_linh");
    PlayerWardrobe_Equip(pw, "quan_wuxia");
    PlayerWardrobe_Equip(pw, "chien_hai_van_du");

    pw->activeStance = PlayerWardrobe_GetCombatStance(pw);

    for (int i = 0; i < WARDROBE_MAX_PRESETS; i++)
    {
        snprintf(pw->presets[i].name, sizeof(pw->presets[i].name), "Diện Mạo %d", i + 1);
        for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
        {
            strncpy(pw->presets[i].equippedIds[s], pw->equippedIds[s], WARDROBE_ID_MAX_LEN - 1);
        }
    }
    pw->activePresetIndex = 0;
}

bool PlayerWardrobe_HasItem(const PlayerWardrobe *pw, const char *itemId)
{
    if (!pw || !Wardrobe_ValidId(itemId))
        return false;
    char c0 = itemId[0];
    for (int i = 0; i < Wardrobe_CollectionCount(pw); i++)
    {
        if (pw->unlockedIds[i][0] == c0 && Wardrobe_ValidId(pw->unlockedIds[i]) && strcmp(pw->unlockedIds[i], itemId) == 0)
            return true;
    }
    return false;
}

bool PlayerWardrobe_UnlockItem(PlayerWardrobe *pw, const char *itemId)
{
    if (!pw || !Wardrobe_ValidId(itemId))
        return false;
    if (PlayerWardrobe_HasItem(pw, itemId))
        return false;

    if (pw->unlockedCount >= 0 && pw->unlockedCount < WARDROBE_MAX_COLLECTION)
    {
        memmove(pw->unlockedIds[pw->unlockedCount++], itemId, strlen(itemId)+1);
        const WardrobeCatalogItem *cat = Wardrobe_GetCatalogItem(itemId);
        TraceLog(LOG_INFO, "WARDROBE: Player '%s' discovered new item: '%s' (%s)",
                 pw->playerId, cat ? cat->name : itemId, itemId);
        return true;
    }
    return false;
}

bool PlayerWardrobe_Equip(PlayerWardrobe *pw, const char *itemId)
{
    if (!pw || !Wardrobe_ValidId(itemId))
        return false;
    const WardrobeCatalogItem *cat = Wardrobe_GetCatalogItem(itemId);
    if (!cat)
    {
        TraceLog(LOG_WARNING, "WARDROBE: Cannot equip unknown item ID '%s'", itemId);
        return false;
    }

    ModularSlot slot = Wardrobe_ItemSlot(cat);
    if (!Wardrobe_ValidSlot(slot)) return false;
    // Preserve existing auto-unlock semantics, but never equip if the collection is full.
    if (!PlayerWardrobe_HasItem(pw, itemId) && !PlayerWardrobe_UnlockItem(pw, itemId)) return false;

    if (cat->itemType == ITEM_TYPE_FULL_OUTFIT || slot == MODULAR_SLOT_FULL_OUTFIT)
    {
        memmove(pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT], cat->id, strlen(cat->id)+1);
    }
    else
    {
        // Preserve outfit switching semantics: other covered equipment stays stored.
        if (slot == MODULAR_SLOT_TORSO || slot == MODULAR_SLOT_LEGS)
        {
            pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT][0] = '\0';
        }
        memmove(pw->equippedIds[slot], cat->id, strlen(cat->id)+1);
    }

    pw->activeStance = PlayerWardrobe_GetCombatStance(pw);
    return true;
}

bool PlayerWardrobe_Unequip(PlayerWardrobe *pw, ModularSlot slot)
{
    if (!pw || slot < 0 || slot >= MODULAR_SLOT_COUNT)
        return false;
    if (slot == MODULAR_SLOT_BASE_BODY)
        return false;

    pw->equippedIds[slot][0] = '\0';
    pw->activeStance = PlayerWardrobe_GetCombatStance(pw);
    return true;
}

const char *PlayerWardrobe_GetEquippedId(const PlayerWardrobe *pw, ModularSlot slot)
{
    if (!pw || slot < 0 || slot >= MODULAR_SLOT_COUNT)
        return "";
    return pw->equippedIds[slot];
}

CombatStance PlayerWardrobe_GetCombatStance(const PlayerWardrobe *pw)
{
    if (!pw)
        return COMBAT_STANCE_UNARMED;
    const WardrobeCatalogItem *weapon=Wardrobe_GetCatalogItem(pw->equippedIds[MODULAR_SLOT_WEAPON_R]);
    const WardrobeCatalogItem *outfit=Wardrobe_GetCatalogItem(pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT]);
    if (weapon && Wardrobe_ItemSlot(weapon)==MODULAR_SLOT_WEAPON_R &&
        !(outfit && Wardrobe_IsOccupied(outfit->occupiedSlots, MODULAR_SLOT_WEAPON_R)))
    {
        return COMBAT_STANCE_SWORD;
    }
    return COMBAT_STANCE_UNARMED;
}

bool PlayerWardrobe_ApplyToInstance(const PlayerWardrobe *pw, ModularInstance *inst)
{
    if (!pw || !inst) return false;
    ModularSystem_Init();
    const WardrobeCatalogItem *full=Wardrobe_GetCatalogItem(pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT]);
    uint32_t occupied=full && Wardrobe_ItemSlot(full)==MODULAR_SLOT_FULL_OUTFIT ? full->occupiedSlots : 0;
    bool hide=full && Wardrobe_ItemSlot(full)==MODULAR_SLOT_FULL_OUTFIT && full->hideBaseBody;
    int indices[MODULAR_SLOT_COUNT];
    // Resolve all registry indices first. Do not change instance state on registry failure.
    for (int s=0; s<MODULAR_SLOT_COUNT; ++s) {
        indices[s]=-1;
        const char *id=pw->equippedIds[s];
        if (!*id) continue;
        const WardrobeCatalogItem *cat=Wardrobe_GetCatalogItem(id);
        if (!cat || Wardrobe_ItemSlot(cat)!=(ModularSlot)s) {
            TraceLog(LOG_WARNING,"WARDROBE: Invalid equipped item in slot %d",s);
            return false;
        }
        if (cat->hideBaseBody && !Wardrobe_IsOccupied(occupied,s)) hide=true;
        int reg=ModularSystem_FindItem(cat->id);
        if (reg<0) reg=ModularSystem_RegisterItem(cat->id,cat->slot,cat->isSkinned,
            cat->boneSocket[0]?cat->boneSocket:NULL,cat->socketOffsetPos,cat->socketOffsetRot,cat->modelPath);
        if (reg<0) return false;
        indices[s]=reg;
    }
    inst->occupiedSlotsMask=occupied; inst->hideBaseBody=hide;
    for (int s=0; s<MODULAR_SLOT_COUNT; ++s)
        ModularInstance_EquipIndex(inst,(ModularSlot)s,indices[s]);
    return true;
}

WardrobeItemStats PlayerWardrobe_GetTotalStats(const PlayerWardrobe *pw)
{
    WardrobeItemStats total = {0};
    total.speedMultiplier = 1.0f;
    if (!pw)
        return total;

    int fullOutfitSlot = MODULAR_SLOT_FULL_OUTFIT;
    const char *fullOutfitId = pw->equippedIds[fullOutfitSlot];
    const WardrobeCatalogItem *fullCat = (fullOutfitId && fullOutfitId[0]) ? Wardrobe_GetCatalogItem(fullOutfitId) : NULL;
    uint32_t occupied = fullCat && Wardrobe_ItemSlot(fullCat)==MODULAR_SLOT_FULL_OUTFIT ? fullCat->occupiedSlots : 0;

    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
    {
        if (Wardrobe_IsOccupied(occupied, s))
            continue;

        const char *itemId = pw->equippedIds[s];
        if (!itemId || itemId[0] == '\0')
            continue;

        const WardrobeCatalogItem *item = Wardrobe_GetCatalogItem(itemId);
        if (!item || Wardrobe_ItemSlot(item)!=(ModularSlot)s)
            continue;

        total.bonusHealth += item->stats.bonusHealth;
        total.bonusMana += item->stats.bonusMana;
        total.speedMultiplier *= item->stats.speedMultiplier > 0.0f ? item->stats.speedMultiplier : 1.0f;
        total.elementalBonus += item->stats.elementalBonus;
        total.elementalResist += item->stats.elementalResist;
        total.manaRegenBonus += item->stats.manaRegenBonus;
        if (item->stats.specialPerk[0] && total.specialPerk[0] == '\0')
        {
            strncpy(total.specialPerk, item->stats.specialPerk, sizeof(total.specialPerk) - 1);
        }
    }
    return total;
}

bool PlayerWardrobe_SavePreset(PlayerWardrobe *pw, int presetIndex, const char *presetName)
{
    if (!pw || presetIndex < 0 || presetIndex >= WARDROBE_MAX_PRESETS)
        return false;
    if (presetName && presetName[0])
    {
        size_t n=strlen(presetName); if(n>=sizeof(pw->presets[presetIndex].name)) n=sizeof(pw->presets[presetIndex].name)-1;
        memmove(pw->presets[presetIndex].name,presetName,n); pw->presets[presetIndex].name[n]=0;
    }
    else
    {
        snprintf(pw->presets[presetIndex].name, sizeof(pw->presets[presetIndex].name), "Diện Mạo %d", presetIndex + 1);
    }
    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
    {
        memcpy(pw->presets[presetIndex].equippedIds[s], pw->equippedIds[s], WARDROBE_ID_MAX_LEN);
        pw->presets[presetIndex].equippedIds[s][WARDROBE_ID_MAX_LEN-1]=0;
    }
    pw->activePresetIndex = presetIndex;
    return true;
}

bool PlayerWardrobe_LoadPreset(PlayerWardrobe *pw, int presetIndex)
{
    if (!pw || presetIndex < 0 || presetIndex >= WARDROBE_MAX_PRESETS)
        return false;
    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
    {
        const char *id = pw->presets[presetIndex].equippedIds[s];
        const WardrobeCatalogItem *cat=Wardrobe_GetCatalogItem(id);
        if (cat && Wardrobe_ItemSlot(cat)==(ModularSlot)s && PlayerWardrobe_HasItem(pw, id))
        {
            memmove(pw->equippedIds[s], id, strlen(id)+1);
        }
        else if (s != MODULAR_SLOT_BASE_BODY)
        {
            pw->equippedIds[s][0] = '\0';
        }
    }
    pw->activeStance = PlayerWardrobe_GetCombatStance(pw);
    pw->activePresetIndex = presetIndex;
    return true;
}

// -----------------------------------------------------------------------------
// Persistence (Save / Load)
// -----------------------------------------------------------------------------

static const char *const s_slotKeys[MODULAR_SLOT_COUNT] = {
    [MODULAR_SLOT_BASE_BODY]="base_body", [MODULAR_SLOT_TORSO]="torso",
    [MODULAR_SLOT_LEGS]="legs", [MODULAR_SLOT_BOOTS]="boots", [MODULAR_SLOT_BRACERS]="bracers",
    [MODULAR_SLOT_HEADGEAR]="headgear", [MODULAR_SLOT_MASK]="mask", [MODULAR_SLOT_HAIR]="hair",
    [MODULAR_SLOT_EYEBROWS]="eyebrows", [MODULAR_SLOT_BEARD]="beard", [MODULAR_SLOT_WAIST]="waist",
    [MODULAR_SLOT_BACK]="back", [MODULAR_SLOT_WEAPON_R]="weapon_r", [MODULAR_SLOT_WEAPON_L]="weapon_l",
    [MODULAR_SLOT_FULL_OUTFIT]="full_outfit"
};
static void JsonWriteString(FILE *f, const char *s, size_t cap)
{
    fputc('"',f);
    for(size_t i=0;i<cap && s[i];++i) {
        unsigned char c=(unsigned char)s[i];
        if(c=='"'||c=='\\') { fputc('\\',f); fputc(c,f); }
        else if(c<32) fprintf(f,"\\u%04x",(unsigned)c);
        else fputc(c,f);
    }
    fputc('"',f);
}
static void JsonWriteEquipment(FILE *f, const char *ids)
{
    fputc('{',f); bool first=true;
    for(int s=0;s<MODULAR_SLOT_COUNT;++s) if(s_slotKeys[s]) {
        if(!first) fputc(',',f);
        first=false;
        fprintf(f,"\n    \"%s\": ",s_slotKeys[s]);
        JsonWriteString(f,ids+(size_t)s*WARDROBE_ID_MAX_LEN,WARDROBE_ID_MAX_LEN);
    }
    fputs("\n  }",f);
}
bool PlayerWardrobe_SaveToFile(const PlayerWardrobe *pw, const char *filePath)
{
    if(!pw || !filePath || !*filePath || pw->unlockedCount<0 || pw->unlockedCount>WARDROBE_MAX_COLLECTION) return false;
    size_t n=strlen(filePath); if(n>SIZE_MAX-5) return false;
    char *temp=malloc(n+5); if(!temp) return false;
    memcpy(temp,filePath,n); memcpy(temp+n,".tmp",5);
    FILE *f=fopen(temp,"wb"); if(!f) { free(temp); return false; }
    fputs("{\n  \"player_id\": ",f); JsonWriteString(f,pw->playerId,sizeof(pw->playerId));
    fputs(",\n  \"equipped\": ",f); JsonWriteEquipment(f,(const char *)&pw->equippedIds);
    fputs(",\n  \"unlocked\": [",f);
    for(int i=0;i<pw->unlockedCount;++i) {
        if(i) fputc(',',f);
        JsonWriteString(f,pw->unlockedIds[i],WARDROBE_ID_MAX_LEN);
    }
    fputs("],\n  \"presets\": [\n",f);
    for(int i=0;i<WARDROBE_MAX_PRESETS;++i) {
        if(i) fputs(",\n",f);
        fputs("  {\"name\": ",f); JsonWriteString(f,pw->presets[i].name,sizeof(pw->presets[i].name));
        fputs(", \"equipped\": ",f); JsonWriteEquipment(f,(const char *)&pw->presets[i].equippedIds); fputc('}',f);
    }
    fprintf(f,"\n  ],\n  \"active_preset\": %d\n}\n",pw->activePresetIndex);
    bool ok=!ferror(f); if(fflush(f)!=0) ok=false; if(fclose(f)!=0) ok=false;
    if(ok) {
#if defined(_WIN32)
        ok=MoveFileExA(temp,filePath,1ul /* REPLACE_EXISTING */ | 8ul /* WRITE_THROUGH */)!=0;
#else
        ok=rename(temp,filePath)==0;
#endif
    }
    if(!ok) { remove(temp); TraceLog(LOG_WARNING,"WARDROBE: Failed to save '%s'",filePath); }
    free(temp); return ok;
}
static bool Wardrobe_ReadEquipment(WardJson obj, PlayerWardrobe *pw, char ids[MODULAR_SLOT_COUNT][WARDROBE_ID_MAX_LEN], bool unlock)
{
    if(!obj.begin || *obj.begin!='{') return false;
    for(int s=0;s<MODULAR_SLOT_COUNT;++s) {
        if(!s_slotKeys[s]) continue;
        WardJson v=JsonField(obj,s_slotKeys[s]);
        if(!v.begin) continue;
        if(*v.begin=='n') { ids[s][0]=0; continue; }
        char id[WARDROBE_ID_MAX_LEN];
        if(!JsonReadString(v,id,sizeof(id))) return false;
        if(!*id) { ids[s][0]=0; continue; }
        const WardrobeCatalogItem *cat=Wardrobe_GetCatalogItem(id);
        if(!cat || Wardrobe_ItemSlot(cat)!=(ModularSlot)s) {
            TraceLog(LOG_WARNING,"WARDROBE: Skipping unavailable or wrong-slot item '%s'",id);
            continue;
        }
        if(!PlayerWardrobe_HasItem(pw,id) && (!unlock || !PlayerWardrobe_UnlockItem(pw,id))) continue;
        memcpy(ids[s],id,strlen(id)+1);
    }
    return true;
}
bool PlayerWardrobe_LoadFromFile(PlayerWardrobe *pw, const char *filePath)
{
    if(!pw || !filePath || !*filePath) return false;
    char *text=LoadFileText(filePath); if(!text) return false;
    WardJson root;
    if(!JsonRoot(text,&root) || *root.begin!='{') { UnloadFileText(text); return false; }
    WardJson equipped=JsonField(root,"equipped"), unlocked=JsonField(root,"unlocked");
    if(!equipped.begin || *equipped.begin!='{' || (unlocked.begin && *unlocked.begin!='[')) { UnloadFileText(text); return false; }
    PlayerWardrobe *next=malloc(sizeof(*next)); if(!next) { UnloadFileText(text); return false; }
    PlayerWardrobe_Init(next,"Player_1");
    WardJson player=JsonField(root,"player_id");
    bool ok=!player.begin || JsonReadString(player,next->playerId,sizeof(next->playerId));
    memset(next->equippedIds,0,sizeof(next->equippedIds));
    const char *p=NULL; WardJson v;
    while(ok && JsonNext(unlocked,&p,&v)) {
        char id[WARDROBE_ID_MAX_LEN];
        if(!JsonReadString(v,id,sizeof(id)) || !Wardrobe_ValidId(id)) { ok=false; break; }
        if(!PlayerWardrobe_HasItem(next,id) && !PlayerWardrobe_UnlockItem(next,id)) ok=false;
    }
    if(ok) ok=Wardrobe_ReadEquipment(equipped,next,next->equippedIds,true);
    if(ok && !next->equippedIds[MODULAR_SLOT_BASE_BODY][0]) {
        if(!PlayerWardrobe_Equip(next,"male_body") && !PlayerWardrobe_Equip(next,"male_body_v5")) ok=false;
    }
    WardJson presets=JsonField(root,"presets");
    if(ok && presets.begin) {
        if(*presets.begin!='[') ok=false;
        p=NULL; int i=0;
        while(ok && JsonNext(presets,&p,&v)) {
            if(i>=WARDROBE_MAX_PRESETS) break; // forward compatible with larger preset arrays
            WardJson name=JsonField(v,"name"), eq=JsonField(v,"equipped");
            if(*v.begin!='{' || (name.begin && !JsonReadString(name,next->presets[i].name,sizeof(next->presets[i].name)))) { ok=false; break; }
            memset(next->presets[i].equippedIds,0,sizeof(next->presets[i].equippedIds));
            if(!Wardrobe_ReadEquipment(eq,next,next->presets[i].equippedIds,false)) { ok=false; break; }
            ++i;
        }
    }
    if(ok && !presets.begin) {
        for(int i=0;i<WARDROBE_MAX_PRESETS;++i)
            memcpy(next->presets[i].equippedIds,next->equippedIds,sizeof(next->equippedIds));
    }
    float active;
    if(JsonFloat(JsonField(root,"active_preset"),&active) && active>=0 && active<WARDROBE_MAX_PRESETS && floorf(active)==active)
        next->activePresetIndex=(int)active;
    if(ok) { next->activeStance=PlayerWardrobe_GetCombatStance(next); *pw=*next; }
    free(next); UnloadFileText(text); return ok;
}

// -----------------------------------------------------------------------------
// Global Wardrobe State Implementation
// -----------------------------------------------------------------------------
static PlayerWardrobe s_globalWardrobe;
static ModularInstance s_globalModularInst;
static bool s_globalWardrobeInitialized = false;
static bool s_globalPersistenceEnabled = true;
static char s_globalSavePath[256] = WARDROBE_DEFAULT_SAVE_PATH;

void Wardrobe_SetGlobalPersistenceEnabled(bool enabled)
{
    s_globalPersistenceEnabled = enabled;
}

void Wardrobe_InitGlobal(const char *savePath)
{
    if (s_globalWardrobeInitialized)
        return;
    Wardrobe_InitCatalog();
    ModularSystem_Init();

    if (savePath && savePath[0] && strlen(savePath)<sizeof(s_globalSavePath))
    {
        strncpy(s_globalSavePath, savePath, sizeof(s_globalSavePath) - 1);
        s_globalSavePath[sizeof(s_globalSavePath) - 1] = '\0';
    }

    else if (savePath && savePath[0]) TraceLog(LOG_WARNING,"WARDROBE: Save path too long; using default path");

    ModularInstance_Init(&s_globalModularInst, MODULAR_TIER_HERO);

    if (FileExists(s_globalSavePath))
    {
        if (!PlayerWardrobe_LoadFromFile(&s_globalWardrobe, s_globalSavePath)) {
            TraceLog(LOG_WARNING,"WARDROBE: Save invalid; using defaults without overwriting original");
            PlayerWardrobe_Init(&s_globalWardrobe,"Hero_Player");
        }
    }
    else
    {
        PlayerWardrobe_Init(&s_globalWardrobe, "Hero_Player");
        if (s_globalPersistenceEnabled)
            PlayerWardrobe_SaveToFile(&s_globalWardrobe, s_globalSavePath);
    }

    if (!PlayerWardrobe_ApplyToInstance(&s_globalWardrobe, &s_globalModularInst))
        TraceLog(LOG_WARNING,"WARDROBE: Initial modular instance synchronization failed");
    s_globalWardrobeInitialized = true;
    TraceLog(LOG_INFO, "WARDROBE: Global wardrobe initialized with save '%s'", s_globalSavePath);
}

PlayerWardrobe *Wardrobe_GetGlobalPlayer(void)
{
    if (!s_globalWardrobeInitialized)
        Wardrobe_InitGlobal(WARDROBE_DEFAULT_SAVE_PATH);
    return &s_globalWardrobe;
}

ModularInstance *Wardrobe_GetGlobalModularInstance(void)
{
    if (!s_globalWardrobeInitialized)
        Wardrobe_InitGlobal(WARDROBE_DEFAULT_SAVE_PATH);
    return &s_globalModularInst;
}

bool Wardrobe_SaveGlobal(void)
{
    if (!s_globalWardrobeInitialized)
        return false;
    return !s_globalPersistenceEnabled ||
           PlayerWardrobe_SaveToFile(&s_globalWardrobe, s_globalSavePath);
}

bool Wardrobe_ApplyGlobal(void)
{
    if (!s_globalWardrobeInitialized)
        return false;
    return PlayerWardrobe_ApplyToInstance(&s_globalWardrobe, &s_globalModularInst);
}

// Global mutation is single-threaded, like the rest of the wardrobe module.
static bool Wardrobe_CommitGlobal(PlayerWardrobe *next)
{
    if (!PlayerWardrobe_ApplyToInstance(next, &s_globalModularInst)) return false;
    s_globalWardrobe=*next;
    if (!Wardrobe_SaveGlobal()) {
        TraceLog(LOG_WARNING,"WARDROBE: Applied in memory, but saving failed");
        return false;
    }
    return true;
}
bool Wardrobe_EquipGlobal(const char *itemId)
{
    if (!s_globalWardrobeInitialized) Wardrobe_InitGlobal(WARDROBE_DEFAULT_SAVE_PATH);
    PlayerWardrobe *next=malloc(sizeof(*next)); if(!next) return false;
    *next=s_globalWardrobe;
    bool ok=PlayerWardrobe_Equip(next,itemId) && Wardrobe_CommitGlobal(next);
    free(next); return ok;
}
bool Wardrobe_UnequipGlobal(ModularSlot slot)
{
    if (!s_globalWardrobeInitialized) Wardrobe_InitGlobal(WARDROBE_DEFAULT_SAVE_PATH);
    PlayerWardrobe *next=malloc(sizeof(*next)); if(!next) return false;
    *next=s_globalWardrobe;
    bool ok=PlayerWardrobe_Unequip(next,slot) && Wardrobe_CommitGlobal(next);
    free(next); return ok;
}

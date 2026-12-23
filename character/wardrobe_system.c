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
#include <direct.h>
// Avoid including windows.h alongside raylib (conflicting API names).
#if defined(_MSC_VER)
__declspec(dllimport) int __stdcall MoveFileExA(const char *, const char *, unsigned long);
#else
__attribute__((dllimport)) int __stdcall MoveFileExA(const char *, const char *, unsigned long);
#endif
#elif defined(__unix__) || defined(__APPLE__)
#include <sys/stat.h>
#include <sys/types.h>
#endif

static WardrobeCatalogItem s_catalog[WARDROBE_MAX_CATALOG_ITEMS];
static int s_catalogCount = 0;
static bool s_catalogInitialized = false;

// Power-of-two open-addressing hash tables (max load factor 50%, O(1) bitwise masking).
// Catalog entries retain their original stable addresses inside s_catalog[].
#define WARDROBE_HASH_CAP  512u
#define WARDROBE_HASH_MASK (WARDROBE_HASH_CAP - 1u)
static int s_idIndex[WARDROBE_HASH_CAP];   // catalog index + 1; 0 means empty
static int s_pathIndex[WARDROBE_HASH_CAP]; // catalog index + 1; 0 means empty

// -----------------------------------------------------------------------------
// String & Path Helpers
// -----------------------------------------------------------------------------

static inline void CopyStrBounded(char *dst, size_t dstCap, const char *src)
{
    if (!dst || dstCap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0;
    for (; i + 1 < dstCap && src[i] != '\0'; ++i)
        dst[i] = src[i];
    dst[i] = '\0';
}

static inline void CopyPathNormalized(char *dst, size_t dstCap, const char *src)
{
    if (!dst || dstCap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    while (src[0] == '.' && (src[1] == '/' || src[1] == '\\'))
        src += 2;
    size_t i = 0;
    for (; i + 1 < dstCap && src[i] != '\0'; ++i)
        dst[i] = (src[i] == '\\') ? '/' : src[i];
    dst[i] = '\0';
}

static inline char Wardrobe_PathChar(char c)
{
    return (c == '\\') ? '/' : c;
}

static inline const char *Wardrobe_SkipDotSlash(const char *p)
{
    while (p[0] == '.' && (p[1] == '/' || p[1] == '\\'))
        p += 2;
    return p;
}

static bool Wardrobe_PathEqual(const char *a, const char *b)
{
    a = Wardrobe_SkipDotSlash(a);
    b = Wardrobe_SkipDotSlash(b);
    while (*a && *b && Wardrobe_PathChar(*a) == Wardrobe_PathChar(*b))
    {
        ++a;
        ++b;
    }
    return !*a && !*b;
}

static bool StrEqIgnoreCase(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b)
    {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool HasGlbExtension(const char *path)
{
    if (!path) return false;
    const char *dot = strrchr(path, '.');
    return dot != NULL && StrEqIgnoreCase(dot, ".glb");
}

static inline uint32_t Wardrobe_IdHash(const char *id)
{
    uint32_t h = 2166136261u;
    while (*id)
        h = (h ^ (unsigned char)*id++) * 16777619u;
    return h & WARDROBE_HASH_MASK;
}

static inline uint32_t Wardrobe_PathHash(const char *path)
{
    path = Wardrobe_SkipDotSlash(path);
    uint32_t h = 2166136261u;
    while (*path)
        h = (h ^ (unsigned char)Wardrobe_PathChar(*path++)) * 16777619u;
    return h & WARDROBE_HASH_MASK;
}

static size_t Wardrobe_IdBucket(const char *id)
{
    size_t b = (size_t)Wardrobe_IdHash(id);
    while (s_idIndex[b] && strcmp(s_catalog[s_idIndex[b] - 1].id, id) != 0)
        b = (b + 1u) & WARDROBE_HASH_MASK;
    return b;
}

static void Wardrobe_PathHashInsert(int catalogIdx)
{
    const char *path = s_catalog[catalogIdx].modelPath;
    if (!path[0]) return;
    size_t b = (size_t)Wardrobe_PathHash(path);
    while (s_pathIndex[b])
    {
        if (Wardrobe_PathEqual(s_catalog[s_pathIndex[b] - 1].modelPath, path))
            return;
        b = (b + 1u) & WARDROBE_HASH_MASK;
    }
    s_pathIndex[b] = catalogIdx + 1;
}

static void Wardrobe_RebuildPathHash(void)
{
    memset(s_pathIndex, 0, sizeof(s_pathIndex));
    for (int i = 0; i < s_catalogCount; ++i)
        Wardrobe_PathHashInsert(i);
}

static inline bool Wardrobe_ValidId(const char *id)
{
    if (!id || !*id) return false;
    for (size_t i = 0; i < WARDROBE_ID_MAX_LEN; ++i)
        if (!id[i]) return true;
    return false;
}

static inline bool Wardrobe_ValidSlot(ModularSlot slot)
{
    return (int)slot >= 0 && (int)slot < MODULAR_SLOT_COUNT;
}

static inline ModularSlot Wardrobe_ItemSlot(const WardrobeCatalogItem *item)
{
    return (item->itemType == ITEM_TYPE_FULL_OUTFIT) ? MODULAR_SLOT_FULL_OUTFIT : item->slot;
}

static inline bool Wardrobe_IsOccupied(uint32_t mask, int slot)
{
    return slot >= 0 && slot < 32 && slot != MODULAR_SLOT_FULL_OUTFIT &&
           (mask & (UINT32_C(1) << slot)) != 0;
}

static inline int Wardrobe_CollectionCount(const PlayerWardrobe *pw)
{
    return (pw->unlockedCount < 0 || pw->unlockedCount > WARDROBE_MAX_COLLECTION) ? 0 : pw->unlockedCount;
}

// -----------------------------------------------------------------------------
// Default Curated Catalog
// -----------------------------------------------------------------------------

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
         .modelPath = "assets/characters/bodies/humanoid/male_body.glb",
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
         .modelPath = "assets/characters/bodies/humanoid/human_male_base.glb",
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
         .modelPath = "assets/characters/bodies/humanoid/male_body_v5.glb",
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
    memset(s_pathIndex, 0, sizeof(s_pathIndex));
    s_catalogInitialized = true;

    RegisterDefaultItems();
    Wardrobe_LoadCatalogFromFile("assets/characters/item_catalog.json");
    Wardrobe_ScanEquipmentFolders("assets/characters/equipment");
    TraceLog(LOG_INFO, "WARDROBE: Catalog initialized with %d items.", s_catalogCount);
}

// -----------------------------------------------------------------------------
// Equipment Folder Auto-Discovery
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
    if (strcmp(folder, "head") == 0 || strcmp(folder, "heads") == 0)
        return MODULAR_SLOT_HEAD;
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
            slot == MODULAR_SLOT_HEAD || slot == MODULAR_SLOT_HAIR || slot == MODULAR_SLOT_EYEBROWS || slot == MODULAR_SLOT_BEARD);
}

static const char *Wardrobe_DefaultSocket(ModularSlot slot)
{
    switch (slot)
    {
    case MODULAR_SLOT_WEAPON_R:
        return "mixamorig:RightHand";
    case MODULAR_SLOT_WEAPON_L:
        return "mixamorig:LeftHand";
    case MODULAR_SLOT_HEAD:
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
        h = (h ^ (unsigned char)id[i]) * 16777619u;
    unsigned char r = (unsigned char)(90 + (h & 0x5Fu));
    unsigned char g = (unsigned char)(90 + ((h >> 8) & 0x5Fu));
    unsigned char b = (unsigned char)(90 + ((h >> 16) & 0x5Fu));
    return (Color){r, g, b, 255};
}

bool Wardrobe_HasModelPath(const char *modelPath)
{
    if (!modelPath || !*modelPath || s_catalogCount <= 0)
        return false;
    size_t b = (size_t)Wardrobe_PathHash(modelPath);
    while (s_pathIndex[b])
    {
        if (Wardrobe_PathEqual(s_catalog[s_pathIndex[b] - 1].modelPath, modelPath))
            return true;
        b = (b + 1u) & WARDROBE_HASH_MASK;
    }
    return false;
}

// Extracts the immediate subdirectory name beneath `equipmentRoot` (supports '/' and '\').
static bool ExtractSlotSubfolder(const char *path, const char *equipmentRoot, char *outFolder, int maxLen)
{
    if (!path || !equipmentRoot || !outFolder || maxLen <= 1)
        return false;
    path = Wardrobe_SkipDotSlash(path);
    equipmentRoot = Wardrobe_SkipDotSlash(equipmentRoot);
    size_t rootLen = strlen(equipmentRoot);
    while (rootLen > 0 && (equipmentRoot[rootLen - 1] == '/' || equipmentRoot[rootLen - 1] == '\\'))
        rootLen--;

    const char *sub = NULL;
    size_t matched = 0;
    while (matched < rootLen && path[matched] &&
           Wardrobe_PathChar(path[matched]) == Wardrobe_PathChar(equipmentRoot[matched]))
        ++matched;

    if (matched == rootLen && (path[rootLen] == '/' || path[rootLen] == '\\'))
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

static int CompareFilePaths(const void *a, const void *b)
{
    const char *pa = *(const char *const *)a;
    const char *pb = *(const char *const *)b;
    if (!pa && !pb) return 0;
    if (!pa) return -1;
    if (!pb) return 1;
    return strcmp(pa, pb);
}

int Wardrobe_ScanEquipmentFolders(const char *equipmentRoot)
{
    if (!equipmentRoot || !*equipmentRoot || !DirectoryExists(equipmentRoot) ||
        s_catalogCount >= WARDROBE_MAX_CATALOG_ITEMS)
        return 0;

    FilePathList files = LoadDirectoryFilesEx(equipmentRoot, NULL, true);
    if (files.count == 0 || !files.paths)
    {
        UnloadDirectoryFiles(files);
        return 0;
    }

    // Sort paths so auto-discovered catalog order is deterministic across OS/filesystems.
    if (files.count > 1)
        qsort(files.paths, (size_t)files.count, sizeof(char *), CompareFilePaths);

    int added = 0;
    for (unsigned int i = 0; i < files.count && s_catalogCount < WARDROBE_MAX_CATALOG_ITEMS; i++)
    {
        const char *path = files.paths[i];
        if (!path || !HasGlbExtension(path))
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

        // Copy out of Raylib's static GetFileNameWithoutExt buffer immediately.
        const char *rawStem = GetFileNameWithoutExt(path);
        if (!Wardrobe_ValidId(rawStem))
            continue;
        char stem[WARDROBE_ID_MAX_LEN];
        CopyStrBounded(stem, sizeof(stem), rawStem);
        if (Wardrobe_GetCatalogItem(stem) != NULL)
            continue;

        WardrobeCatalogItem item = {0};
        const char *cleanPath = Wardrobe_SkipDotSlash(path);
        if (strlen(cleanPath) >= sizeof(item.modelPath))
            continue;

        CopyStrBounded(item.id, sizeof(item.id), stem);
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
        CopyStrBounded(item.unlockHint, sizeof(item.unlockHint), "Tự động nhận diện");
        item.stats.speedMultiplier = 1.0f;
        item.isSkinned = Wardrobe_FolderIsSkinned(slot);
        if (!item.isSkinned)
            CopyStrBounded(item.boneSocket, sizeof(item.boneSocket), Wardrobe_DefaultSocket(slot));
        CopyPathNormalized(item.modelPath, sizeof(item.modelPath), cleanPath);
        item.uiColor = Wardrobe_AutoColor(item.id);

        if (Wardrobe_RegisterItem(&item))
        {
            added++;
            TraceLog(LOG_INFO, "WARDROBE: Auto-discovered '%s' -> slot %d (%s)", item.id, (int)slot, item.modelPath);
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
    memset(s_pathIndex, 0, sizeof(s_pathIndex));
    s_catalogInitialized = false;
    TraceLog(LOG_INFO, "WARDROBE: Catalog shutdown.");
}

static ModularSlot ParseSlotName(const char *name)
{
    if (!name || !*name)
        return (ModularSlot)-1;
    if (StrEqIgnoreCase(name, "base_body"))   return MODULAR_SLOT_BASE_BODY;
    if (StrEqIgnoreCase(name, "head"))        return MODULAR_SLOT_HEAD;
    if (StrEqIgnoreCase(name, "hair"))        return MODULAR_SLOT_HAIR;
    if (StrEqIgnoreCase(name, "eyebrows"))    return MODULAR_SLOT_EYEBROWS;
    if (StrEqIgnoreCase(name, "beard"))       return MODULAR_SLOT_BEARD;
    if (StrEqIgnoreCase(name, "headgear"))    return MODULAR_SLOT_HEADGEAR;
    if (StrEqIgnoreCase(name, "mask"))        return MODULAR_SLOT_MASK;
    if (StrEqIgnoreCase(name, "torso"))       return MODULAR_SLOT_TORSO;
    if (StrEqIgnoreCase(name, "legs"))        return MODULAR_SLOT_LEGS;
    if (StrEqIgnoreCase(name, "boots"))       return MODULAR_SLOT_BOOTS;
    if (StrEqIgnoreCase(name, "bracers"))     return MODULAR_SLOT_BRACERS;
    if (StrEqIgnoreCase(name, "waist"))       return MODULAR_SLOT_WAIST;
    if (StrEqIgnoreCase(name, "back"))        return MODULAR_SLOT_BACK;
    if (StrEqIgnoreCase(name, "weapon_r"))    return MODULAR_SLOT_WEAPON_R;
    if (StrEqIgnoreCase(name, "weapon_l"))    return MODULAR_SLOT_WEAPON_L;
    if (StrEqIgnoreCase(name, "full_outfit")) return MODULAR_SLOT_FULL_OUTFIT;
    return (ModularSlot)-1;
}

static WardrobeElement ParseElementName(const char *name)
{
    if (!name) return WARDROBE_ELEM_NONE;
    if (StrEqIgnoreCase(name, "metal") || StrEqIgnoreCase(name, "kim"))      return WARDROBE_ELEM_METAL;
    if (StrEqIgnoreCase(name, "wood")  || StrEqIgnoreCase(name, "moc"))      return WARDROBE_ELEM_WOOD;
    if (StrEqIgnoreCase(name, "water") || StrEqIgnoreCase(name, "thuy"))     return WARDROBE_ELEM_WATER;
    if (StrEqIgnoreCase(name, "fire")  || StrEqIgnoreCase(name, "hoa"))      return WARDROBE_ELEM_FIRE;
    if (StrEqIgnoreCase(name, "earth") || StrEqIgnoreCase(name, "tho"))      return WARDROBE_ELEM_EARTH;
    if (StrEqIgnoreCase(name, "taiji") || StrEqIgnoreCase(name, "thai_cuc")) return WARDROBE_ELEM_TAIJI;
    return WARDROBE_ELEM_NONE;
}

static WardrobeRarity ParseRarityName(const char *name)
{
    if (!name) return WARDROBE_RARITY_COMMON;
    if (StrEqIgnoreCase(name, "uncommon"))  return WARDROBE_RARITY_UNCOMMON;
    if (StrEqIgnoreCase(name, "rare"))      return WARDROBE_RARITY_RARE;
    if (StrEqIgnoreCase(name, "epic"))      return WARDROBE_RARITY_EPIC;
    if (StrEqIgnoreCase(name, "legendary")) return WARDROBE_RARITY_LEGENDARY;
    return WARDROBE_RARITY_COMMON;
}

static WardrobeUnlockType ParseUnlockType(const char *name)
{
    if (!name) return UNLOCK_TYPE_DEFAULT;
    if (StrEqIgnoreCase(name, "exploration")) return UNLOCK_TYPE_EXPLORATION;
    if (StrEqIgnoreCase(name, "boss_drop"))   return UNLOCK_TYPE_BOSS_DROP;
    if (StrEqIgnoreCase(name, "crafting"))    return UNLOCK_TYPE_CRAFTING;
    if (StrEqIgnoreCase(name, "achievement")) return UNLOCK_TYPE_ACHIEVEMENT;
    return UNLOCK_TYPE_DEFAULT;
}

// -----------------------------------------------------------------------------
// Bounded Single-Pass JSON Reader (Zero-copy spans, O(N) object/array iteration)
// -----------------------------------------------------------------------------

typedef struct { const char *begin, *end; } WardJson;

static inline const char *JsonWs(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    return p;
}

static inline int JsonHex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool JsonCodeUnit(const char **p, unsigned *u)
{
    *u = 0;
    for (int i = 0; i < 4; ++i)
    {
        int h = JsonHex(**p);
        if (h < 0) return false;
        *u = (*u << 4) | (unsigned)h;
        ++*p;
    }
    return true;
}

static const char *JsonString(const char *p, char *out, size_t cap)
{
    if (!p || *p++ != '"') return NULL;
    size_t n = 0;
    bool fits = true;
    while (*p && *p != '"')
    {
        unsigned char bytes[4];
        size_t count = 1;
        unsigned c = (unsigned char)*p++;
        if (c < 32u) return NULL;
        if (c == '\\')
        {
            c = (unsigned char)*p;
            if (!c) return NULL;
            ++p;
            switch (c)
            {
            case '"': case '\\': case '/': break;
            case 'b': c = 8; break;
            case 'f': c = 12; break;
            case 'n': c = 10; break;
            case 'r': c = 13; break;
            case 't': c = 9; break;
            case 'u':
            {
                if (!JsonCodeUnit(&p, &c)) return NULL;
                if (c >= 0xd800u && c <= 0xdbffu)
                {
                    if (*p != '\\' || p[1] != 'u') return NULL;
                    p += 2;
                    unsigned low;
                    if (!JsonCodeUnit(&p, &low) || low < 0xdc00u || low > 0xdfffu) return NULL;
                    c = 0x10000u + ((c - 0xd800u) << 10) + (low - 0xdc00u);
                }
                else if (c >= 0xdc00u && c <= 0xdfffu)
                {
                    return NULL;
                }
                if (c == 0u && out) fits = false; // C strings cannot represent embedded NUL.
                if (c >= 0x10000u)
                {
                    bytes[0] = (unsigned char)(0xf0u | (c >> 18));
                    bytes[1] = (unsigned char)(0x80u | ((c >> 12) & 63u));
                    bytes[2] = (unsigned char)(0x80u | ((c >> 6) & 63u));
                    bytes[3] = (unsigned char)(0x80u | (c & 63u));
                    count = 4;
                }
                else if (c >= 0x800u)
                {
                    bytes[0] = (unsigned char)(0xe0u | (c >> 12));
                    bytes[1] = (unsigned char)(0x80u | ((c >> 6) & 63u));
                    bytes[2] = (unsigned char)(0x80u | (c & 63u));
                    count = 3;
                }
                else if (c >= 0x80u)
                {
                    bytes[0] = (unsigned char)(0xc0u | (c >> 6));
                    bytes[1] = (unsigned char)(0x80u | (c & 63u));
                    count = 2;
                }
                break;
            }
            default: return NULL;
            }
        }
        if (count == 1) bytes[0] = (unsigned char)c;
        if (out && fits)
        {
            if (n >= cap || count >= cap - n) fits = false;
            else { memcpy(out + n, bytes, count); n += count; }
        }
    }
    if (*p != '"') return NULL;
    if (out)
    {
        if (!fits || n >= cap) return NULL;
        out[n] = '\0';
    }
    return p + 1;
}

static inline bool JsonDigit(char c) { return c >= '0' && c <= '9'; }

static const char *JsonNumber(const char *p)
{
    if (*p == '-') ++p;
    if (*p == '0') ++p;
    else
    {
        if (*p < '1' || *p > '9') return NULL;
        do { ++p; } while (JsonDigit(*p));
    }
    if (*p == '.')
    {
        ++p;
        if (!JsonDigit(*p)) return NULL;
        do { ++p; } while (JsonDigit(*p));
    }
    if (*p == 'e' || *p == 'E')
    {
        ++p;
        if (*p == '+' || *p == '-') ++p;
        if (!JsonDigit(*p)) return NULL;
        do { ++p; } while (JsonDigit(*p));
    }
    return p;
}

static const char *JsonSkip(const char *p, unsigned depth)
{
    if (!p || depth > 64u) return NULL;
    p = JsonWs(p);
    if (*p == '"') return JsonString(p, NULL, 0);
    if (*p == '{' || *p == '[')
    {
        bool object = (*p == '{');
        char close = object ? '}' : ']';
        p = JsonWs(p + 1);
        if (*p == close) return p + 1;
        for (;;)
        {
            if (object)
            {
                p = JsonString(p, NULL, 0);
                if (!p) return NULL;
                p = JsonWs(p);
                if (*p != ':') return NULL;
                ++p;
            }
            p = JsonSkip(p, depth + 1u);
            if (!p) return NULL;
            p = JsonWs(p);
            if (*p == close) return p + 1;
            if (*p != ',') return NULL;
            p = JsonWs(p + 1);
        }
    }
    if (strncmp(p, "true", 4) == 0 || strncmp(p, "null", 4) == 0) return p + 4;
    if (strncmp(p, "false", 5) == 0) return p + 5;
    return JsonNumber(p);
}

static bool JsonRoot(const char *text, WardJson *v)
{
    if (!text) return false;
    // Optional UTF-8 BOM.
    if ((unsigned char)text[0] == 0xEFu && (unsigned char)text[1] == 0xBBu && (unsigned char)text[2] == 0xBFu)
        text += 3;
    v->begin = JsonWs(text);
    v->end = JsonSkip(v->begin, 0);
    return v->end != NULL && *JsonWs(v->end) == '\0';
}

// Single-pass member iterator for JSON objects (O(1) per field).
static bool JsonNextMember(WardJson obj, const char **cursor, char *keyOut, size_t keyCap, WardJson *valOut)
{
    if (!obj.begin || *obj.begin != '{') return false;
    const char *p = JsonWs(*cursor ? *cursor : obj.begin + 1);
    if (p >= obj.end || *p == '}') return false;

    const char *afterKey = JsonString(p, keyOut, keyCap);
    if (!afterKey)
    {
        // Key longer than keyCap: skip cleanly and expose empty key.
        afterKey = JsonString(p, NULL, 0);
        if (!afterKey) return false;
        if (keyOut && keyCap > 0) keyOut[0] = '\0';
    }
    p = JsonWs(afterKey);
    if (p >= obj.end || *p != ':') return false;
    p = JsonWs(p + 1);
    const char *valEnd = JsonSkip(p, 0);
    if (!valEnd || valEnd > obj.end) return false;

    valOut->begin = p;
    valOut->end = valEnd;
    p = JsonWs(valEnd);
    *cursor = (*p == ',') ? (p + 1) : p;
    return true;
}

static bool JsonNext(WardJson array, const char **cursor, WardJson *v)
{
    if (!array.begin || *array.begin != '[') return false;
    const char *p = JsonWs(*cursor ? *cursor : array.begin + 1);
    if (p >= array.end || *p == ']') return false;
    const char *end = JsonSkip(p, 0);
    if (!end || end > array.end) return false;
    v->begin = p;
    v->end = end;
    p = JsonWs(end);
    *cursor = (*p == ',') ? (p + 1) : p;
    return true;
}

static WardJson JsonField(WardJson obj, const char *key)
{
    const char *cursor = NULL;
    char k[64];
    WardJson v;
    while (JsonNextMember(obj, &cursor, k, sizeof(k), &v))
    {
        if (k[0] && strcmp(k, key) == 0)
            return v;
    }
    return (WardJson){0};
}

static bool JsonReadString(WardJson v, char *out, size_t cap)
{
    if (!v.begin || *v.begin != '"' || !cap) return false;
    char local[512];
    char *tmp = (cap <= sizeof(local)) ? local : (char *)malloc(cap);
    if (!tmp) return false;
    bool ok = (JsonString(v.begin, tmp, cap) == v.end);
    if (ok) memcpy(out, tmp, strlen(tmp) + 1);
    if (tmp != local) free(tmp);
    return ok;
}

static bool JsonFloat(WardJson v, float *out)
{
    if (!v.begin || (*v.begin != '-' && !JsonDigit(*v.begin))) return false;
    char *end;
    float n = strtof(v.begin, &end);
    if (end != v.end || !isfinite(n)) return false;
    *out = n;
    return true;
}

static int JsonFloatArray(WardJson arr, float *values, int max)
{
    const char *p = NULL;
    WardJson v;
    int count = 0;
    while (JsonNext(arr, &p, &v))
    {
        if (count >= max || !JsonFloat(v, &values[count])) return -1;
        ++count;
    }
    return count;
}

static bool JsonVec3(WardJson v, Vector3 *out)
{
    float arr[3];
    if (JsonFloatArray(v, arr, 3) != 3) return false;
    *out = (Vector3){arr[0], arr[1], arr[2]};
    return true;
}

static bool JsonColor(WardJson v, Color *out)
{
    float arr[4] = {255.0f, 255.0f, 255.0f, 255.0f};
    int n = JsonFloatArray(v, arr, 4);
    if (n != 3 && n != 4) return false;
    for (int i = 0; i < 4; ++i)
        arr[i] = fminf(255.0f, fmaxf(0.0f, arr[i]));
    *out = (Color){(unsigned char)arr[0], (unsigned char)arr[1], (unsigned char)arr[2], (unsigned char)arr[3]};
    return true;
}

static bool JsonBodyCoverage(WardJson object, ModularBodyCoverage coverage[MODULAR_MAX_BODY_COVERAGE])
{
    if (!object.begin || *object.begin != '{') return false;

    const char *cursor = NULL;
    char bodyId[sizeof(coverage[0].bodyId)];
    WardJson meshes;
    int count = 0;
    while (JsonNextMember(object, &cursor, bodyId, sizeof(bodyId), &meshes))
    {
        if (count >= MODULAR_MAX_BODY_COVERAGE || !Wardrobe_ValidId(bodyId) || *meshes.begin != '[')
            return false;

        uint32_t mask = 0;
        const char *meshCursor = NULL;
        WardJson mesh;
        while (JsonNext(meshes, &meshCursor, &mesh))
        {
            float index;
            if (!JsonFloat(mesh, &index) || index < 0.0f || index >= 32.0f || index != (int)index)
                return false;
            mask |= UINT32_C(1) << (int)index;
        }
        if (!mask) return false;
        CopyStrBounded(coverage[count].bodyId, sizeof(coverage[count].bodyId), bodyId);
        coverage[count++].hiddenMeshes = mask;
    }
    return true;
}

static bool JsonBool(WardJson v, bool fallback)
{
    if (!v.begin) return fallback;
    if (*v.begin == 't') return true;
    if (*v.begin == 'f') return false;
    return fallback;
}

static bool Wardrobe_LoadItemObject(WardJson obj)
{
    char idBuf[WARDROBE_ID_MAX_LEN] = {0};
    WardJson idField = JsonField(obj, "id");
    if (!JsonReadString(idField, idBuf, sizeof(idBuf)) || !Wardrobe_ValidId(idBuf))
        return false;

    WardrobeCatalogItem item = {0};
    const WardrobeCatalogItem *existing = Wardrobe_GetCatalogItem(idBuf);
    if (existing)
    {
        item = *existing;
    }
    else
    {
        item.slot = (ModularSlot)-1;
        item.itemType = ITEM_TYPE_MODULAR;
        item.stats.speedMultiplier = 1.0f;
        item.uiColor = WHITE;
    }
    CopyStrBounded(item.id, sizeof(item.id), idBuf);

    bool hasSlot = (existing != NULL);
    bool hasIsSkinned = false;
    bool hasBoneSocket = false;
    bool hasOccupiedSlots = false;

    const char *cursor = NULL;
    char key[64];
    WardJson val;
    while (JsonNextMember(obj, &cursor, key, sizeof(key), &val))
    {
        if (strcmp(key, "name") == 0)
            JsonReadString(val, item.name, sizeof(item.name));
        else if (strcmp(key, "description") == 0)
            JsonReadString(val, item.description, sizeof(item.description));
        else if (strcmp(key, "source") == 0)
            JsonReadString(val, item.source, sizeof(item.source));
        else if (strcmp(key, "item_type") == 0)
        {
            char typeBuf[32];
            if (JsonReadString(val, typeBuf, sizeof(typeBuf)))
            {
                if (StrEqIgnoreCase(typeBuf, "full_outfit"))
                {
                    item.itemType = ITEM_TYPE_FULL_OUTFIT;
                    if (!hasOccupiedSlots) item.occupiedSlots = MODULAR_OCCUPIED_OUTFIT;
                }
                else
                {
                    item.itemType = ITEM_TYPE_MODULAR;
                    if (!hasOccupiedSlots) item.occupiedSlots = 0;
                }
            }
        }
        else if (strcmp(key, "unlock_type") == 0)
        {
            char unlockBuf[32];
            if (JsonReadString(val, unlockBuf, sizeof(unlockBuf)))
                item.unlockType = ParseUnlockType(unlockBuf);
        }
        else if (strcmp(key, "unlock_hint") == 0)
            JsonReadString(val, item.unlockHint, sizeof(item.unlockHint));
        else if (strcmp(key, "slot") == 0)
        {
            char slotBuf[32];
            if (!JsonReadString(val, slotBuf, sizeof(slotBuf))) return false;
            ModularSlot parsed = ParseSlotName(slotBuf);
            if (!Wardrobe_ValidSlot(parsed)) return false;
            item.slot = parsed;
            hasSlot = true;
            if (parsed == MODULAR_SLOT_FULL_OUTFIT)
            {
                item.itemType = ITEM_TYPE_FULL_OUTFIT;
                if (!hasOccupiedSlots) item.occupiedSlots = MODULAR_OCCUPIED_OUTFIT;
            }
        }
        else if (strcmp(key, "occupied_slots") == 0)
        {
            if (val.begin && *val.begin == '[')
            {
                uint32_t mask = 0;
                const char *ap = NULL;
                WardJson sv;
                while (JsonNext(val, &ap, &sv))
                {
                    char sb[32];
                    if (JsonReadString(sv, sb, sizeof(sb)))
                    {
                        ModularSlot ms = ParseSlotName(sb);
                        if (Wardrobe_ValidSlot(ms) && ms != MODULAR_SLOT_FULL_OUTFIT)
                            mask |= (UINT32_C(1) << (int)ms);
                    }
                }
                item.occupiedSlots = mask;
                hasOccupiedSlots = true;
            }
        }
        else if (strcmp(key, "element") == 0)
        {
            char elemBuf[32];
            if (JsonReadString(val, elemBuf, sizeof(elemBuf)))
                item.element = ParseElementName(elemBuf);
        }
        else if (strcmp(key, "rarity") == 0)
        {
            char rarBuf[32];
            if (JsonReadString(val, rarBuf, sizeof(rarBuf)))
                item.rarity = ParseRarityName(rarBuf);
        }
        else if (strcmp(key, "is_skinned") == 0)
        {
            item.isSkinned = JsonBool(val, item.isSkinned);
            hasIsSkinned = true;
        }
        else if (strcmp(key, "hide_base_body") == 0)
        {
            item.hideBaseBody = JsonBool(val, item.hideBaseBody);
        }
        else if (strcmp(key, "body_coverage") == 0)
        {
            if (!JsonBodyCoverage(val, item.bodyCoverage)) return false;
        }
        else if (strcmp(key, "bone_socket") == 0)
        {
            if (JsonReadString(val, item.boneSocket, sizeof(item.boneSocket)))
                hasBoneSocket = true;
        }
        else if (strcmp(key, "socket_offset_pos") == 0)
            JsonVec3(val, &item.socketOffsetPos);
        else if (strcmp(key, "socket_offset_rot") == 0)
            JsonVec3(val, &item.socketOffsetRot);
        else if (strcmp(key, "model_path") == 0)
        {
            char pathBuf[sizeof(item.modelPath)];
            if (!JsonReadString(val, pathBuf, sizeof(pathBuf))) return false;
            CopyPathNormalized(item.modelPath, sizeof(item.modelPath), pathBuf);
        }
        else if (strcmp(key, "ui_color") == 0)
            JsonColor(val, &item.uiColor);
        else if (strcmp(key, "stats") == 0 && val.begin && *val.begin == '{')
        {
            const char *sc = NULL;
            char sk[64];
            WardJson sv;
            while (JsonNextMember(val, &sc, sk, sizeof(sk), &sv))
            {
                float f;
                if (strcmp(sk, "bonus_health") == 0 && JsonFloat(sv, &f))
                    item.stats.bonusHealth = f;
                else if (strcmp(sk, "bonus_mana") == 0 && JsonFloat(sv, &f))
                    item.stats.bonusMana = f;
                else if (strcmp(sk, "speed_multiplier") == 0 && JsonFloat(sv, &f))
                    item.stats.speedMultiplier = f;
                else if (strcmp(sk, "elemental_bonus") == 0 && JsonFloat(sv, &f))
                    item.stats.elementalBonus = f;
                else if (strcmp(sk, "elemental_resist") == 0 && JsonFloat(sv, &f))
                    item.stats.elementalResist = f;
                else if (strcmp(sk, "mana_regen_bonus") == 0 && JsonFloat(sv, &f))
                    item.stats.manaRegenBonus = f;
                else if (strcmp(sk, "special_perk") == 0)
                    JsonReadString(sv, item.stats.specialPerk, sizeof(item.stats.specialPerk));
            }
        }
    }

    // Resolve slot/isSkinned/socket defaults after all fields are parsed (order-independent).
    if (!hasSlot)
    {
        if (item.itemType == ITEM_TYPE_FULL_OUTFIT)
            item.slot = MODULAR_SLOT_FULL_OUTFIT;
        else
            return false;
    }
    if (!hasIsSkinned && !existing)
        item.isSkinned = Wardrobe_FolderIsSkinned(item.slot);
    if (!hasBoneSocket && !existing && !item.isSkinned)
        CopyStrBounded(item.boneSocket, sizeof(item.boneSocket), Wardrobe_DefaultSocket(item.slot));

    return Wardrobe_RegisterItem(&item);
}

// Support array and object wrappers, but only direct item objects with an "id".
static void Wardrobe_LoadItemTree(WardJson v, int *accepted, int *rejected)
{
    if (!v.begin) return;
    if (*v.begin == '{')
    {
        if (JsonField(v, "id").begin)
        {
            if (Wardrobe_LoadItemObject(v)) ++*accepted;
            else ++*rejected;
            return;
        }
        const char *cursor = NULL;
        char k[64];
        WardJson child;
        while (JsonNextMember(v, &cursor, k, sizeof(k), &child))
        {
            if (child.begin && (*child.begin == '{' || *child.begin == '['))
                Wardrobe_LoadItemTree(child, accepted, rejected);
        }
    }
    else if (*v.begin == '[')
    {
        const char *p = NULL;
        WardJson child;
        while (JsonNext(v, &p, &child))
            Wardrobe_LoadItemTree(child, accepted, rejected);
    }
}

bool Wardrobe_LoadCatalogFromFile(const char *jsonPath)
{
    if (!jsonPath || !*jsonPath) return false;
    char *text = LoadFileText(jsonPath);
    if (!text) return false;
    WardJson root;
    int accepted = 0, rejected = 0;
    bool ok = JsonRoot(text, &root) && (*root.begin == '{' || *root.begin == '[');
    if (ok) Wardrobe_LoadItemTree(root, &accepted, &rejected);
    UnloadFileText(text);
    if (!ok || rejected)
        TraceLog(LOG_WARNING, "WARDROBE: Invalid catalog or entries (%d rejected): %s", rejected, jsonPath);
    return ok && rejected == 0;
}

bool Wardrobe_RegisterItem(const WardrobeCatalogItem *item)
{
    if (!item || !Wardrobe_ValidId(item->id) || !Wardrobe_ValidSlot(item->slot))
        return false;

    WardrobeCatalogItem value = *item;
    // Ensure external callers cannot publish unterminated string fields.
#define TERMINATE(field) value.field[sizeof(value.field) - 1] = '\0'
    TERMINATE(name);
    TERMINATE(description);
    TERMINATE(source);
    TERMINATE(unlockHint);
    TERMINATE(boneSocket);
    TERMINATE(modelPath);
    TERMINATE(stats.specialPerk);
#undef TERMINATE

    if (value.modelPath[0])
    {
        char normPath[sizeof(value.modelPath)];
        CopyPathNormalized(normPath, sizeof(normPath), value.modelPath);
        CopyStrBounded(value.modelPath, sizeof(value.modelPath), normPath);
    }

    if (value.slot == MODULAR_SLOT_FULL_OUTFIT || value.itemType == ITEM_TYPE_FULL_OUTFIT)
    {
        value.slot = MODULAR_SLOT_FULL_OUTFIT;
        value.itemType = ITEM_TYPE_FULL_OUTFIT;
    }

    if (!isfinite(value.stats.bonusHealth) || !isfinite(value.stats.bonusMana) ||
        !isfinite(value.stats.speedMultiplier) || !isfinite(value.stats.elementalBonus) ||
        !isfinite(value.stats.elementalResist) || !isfinite(value.stats.manaRegenBonus) ||
        !isfinite(value.socketOffsetPos.x) || !isfinite(value.socketOffsetPos.y) || !isfinite(value.socketOffsetPos.z) ||
        !isfinite(value.socketOffsetRot.x) || !isfinite(value.socketOffsetRot.y) || !isfinite(value.socketOffsetRot.z))
        return false;

    size_t b = Wardrobe_IdBucket(value.id);
    if (s_idIndex[b])
    {
        int idx = s_idIndex[b] - 1;
        bool pathChanged = !Wardrobe_PathEqual(s_catalog[idx].modelPath, value.modelPath);
        s_catalog[idx] = value;
        if (pathChanged)
            Wardrobe_RebuildPathHash();
        return true;
    }

    if (s_catalogCount >= WARDROBE_MAX_CATALOG_ITEMS)
        return false;

    int newIdx = s_catalogCount++;
    s_catalog[newIdx] = value;
    s_idIndex[b] = newIdx + 1;
    Wardrobe_PathHashInsert(newIdx);
    return true;
}

const WardrobeCatalogItem *Wardrobe_GetCatalogItem(const char *id)
{
    if (!Wardrobe_ValidId(id) || s_catalogCount <= 0)
        return NULL;
    int i = s_idIndex[Wardrobe_IdBucket(id)];
    return i ? &s_catalog[i - 1] : NULL;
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
    CopyStrBounded(pw->playerId, sizeof(pw->playerId), playerId ? playerId : "Hero_1");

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
        memcpy(pw->presets[i].equippedIds, pw->equippedIds, sizeof(pw->equippedIds));
    }
    pw->activePresetIndex = 0;
}

bool PlayerWardrobe_HasItem(const PlayerWardrobe *pw, const char *itemId)
{
    if (!pw || !Wardrobe_ValidId(itemId))
        return false;
    const char c0 = itemId[0];
    const int count = Wardrobe_CollectionCount(pw);
    for (int i = 0; i < count; i++)
    {
        if (pw->unlockedIds[i][0] == c0 &&
            strncmp(pw->unlockedIds[i], itemId, WARDROBE_ID_MAX_LEN) == 0)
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
        CopyStrBounded(pw->unlockedIds[pw->unlockedCount++], WARDROBE_ID_MAX_LEN, itemId);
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
    // Preserve auto-unlock semantics, but never equip if the collection is full.
    if (!PlayerWardrobe_HasItem(pw, itemId) && !PlayerWardrobe_UnlockItem(pw, itemId))
        return false;

    if (cat->itemType == ITEM_TYPE_FULL_OUTFIT || slot == MODULAR_SLOT_FULL_OUTFIT)
    {
        CopyStrBounded(pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT], WARDROBE_ID_MAX_LEN, cat->id);
    }
    else
    {
        // Preserve outfit switching semantics: other covered equipment stays stored.
        if (slot == MODULAR_SLOT_TORSO || slot == MODULAR_SLOT_LEGS)
            pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT][0] = '\0';
        CopyStrBounded(pw->equippedIds[slot], WARDROBE_ID_MAX_LEN, cat->id);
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
    const WardrobeCatalogItem *weapon = Wardrobe_GetCatalogItem(pw->equippedIds[MODULAR_SLOT_WEAPON_R]);
    const WardrobeCatalogItem *outfit = Wardrobe_GetCatalogItem(pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT]);
    if (weapon && Wardrobe_ItemSlot(weapon) == MODULAR_SLOT_WEAPON_R &&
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

    const WardrobeCatalogItem *full = Wardrobe_GetCatalogItem(pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT]);
    uint32_t occupied = (full && Wardrobe_ItemSlot(full) == MODULAR_SLOT_FULL_OUTFIT) ? full->occupiedSlots : 0u;
    bool hide = (full && Wardrobe_ItemSlot(full) == MODULAR_SLOT_FULL_OUTFIT && full->hideBaseBody);

    ModularLoadout loadout;
    // Resolve all registry indices first; do not mutate instance state on registry failure.
    for (int s = 0; s < MODULAR_SLOT_COUNT; ++s)
    {
        loadout.itemIndices[s] = -1;
        const char *id = pw->equippedIds[s];
        if (!*id) continue;

        const WardrobeCatalogItem *cat = Wardrobe_GetCatalogItem(id);
        if (!cat || Wardrobe_ItemSlot(cat) != (ModularSlot)s)
        {
            TraceLog(LOG_WARNING, "WARDROBE: Invalid equipped item in slot %d", s);
            return false;
        }
        if (cat->hideBaseBody && !Wardrobe_IsOccupied(occupied, s))
            hide = true;

        int reg = ModularSystem_FindItem(cat->id);
        if (reg < 0)
        {
            reg = ModularSystem_RegisterItem(cat->id, cat->slot, cat->isSkinned,
                                             cat->boneSocket[0] ? cat->boneSocket : NULL,
                                             cat->socketOffsetPos, cat->socketOffsetRot,
                                             cat->modelPath);
        }
        if (reg < 0) return false;
        ModularSystem_SetBodyCoverage(reg, cat->bodyCoverage);
        loadout.itemIndices[s] = reg;
    }

    return ModularInstance_ApplyLoadout(inst, &loadout, occupied, hide);
}

WardrobeItemStats PlayerWardrobe_GetTotalStats(const PlayerWardrobe *pw)
{
    WardrobeItemStats total = {0};
    total.speedMultiplier = 1.0f;
    if (!pw)
        return total;

    const char *fullOutfitId = pw->equippedIds[MODULAR_SLOT_FULL_OUTFIT];
    const WardrobeCatalogItem *fullCat = (fullOutfitId && fullOutfitId[0])
        ? Wardrobe_GetCatalogItem(fullOutfitId)
        : NULL;
    uint32_t occupied = (fullCat && Wardrobe_ItemSlot(fullCat) == MODULAR_SLOT_FULL_OUTFIT)
        ? fullCat->occupiedSlots
        : 0u;

    int bestPerkScore = -1;
    const char *bestPerk = NULL;

    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
    {
        if (Wardrobe_IsOccupied(occupied, s))
            continue;

        const char *itemId = pw->equippedIds[s];
        if (!itemId || itemId[0] == '\0')
            continue;

        const WardrobeCatalogItem *item = Wardrobe_GetCatalogItem(itemId);
        if (!item || Wardrobe_ItemSlot(item) != (ModularSlot)s)
            continue;

        total.bonusHealth += item->stats.bonusHealth;
        total.bonusMana += item->stats.bonusMana;
        total.speedMultiplier *= (item->stats.speedMultiplier > 0.0f) ? item->stats.speedMultiplier : 1.0f;
        total.elementalBonus += item->stats.elementalBonus;
        total.elementalResist += item->stats.elementalResist;
        total.manaRegenBonus += item->stats.manaRegenBonus;

        // Highlight the highest-rarity equipped gear perk (preferring equipment over base body on ties).
        if (item->stats.specialPerk[0])
        {
            int score = ((int)item->rarity * 2) + ((s != MODULAR_SLOT_BASE_BODY) ? 1 : 0);
            if (score > bestPerkScore)
            {
                bestPerkScore = score;
                bestPerk = item->stats.specialPerk;
            }
        }
    }

    if (bestPerk)
        CopyStrBounded(total.specialPerk, sizeof(total.specialPerk), bestPerk);
    return total;
}

bool PlayerWardrobe_SavePreset(PlayerWardrobe *pw, int presetIndex, const char *presetName)
{
    if (!pw || presetIndex < 0 || presetIndex >= WARDROBE_MAX_PRESETS)
        return false;
    if (presetName && presetName[0])
    {
        CopyStrBounded(pw->presets[presetIndex].name, sizeof(pw->presets[presetIndex].name), presetName);
    }
    else
    {
        snprintf(pw->presets[presetIndex].name, sizeof(pw->presets[presetIndex].name), "Diện Mạo %d", presetIndex + 1);
    }
    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
    {
        CopyStrBounded(pw->presets[presetIndex].equippedIds[s], WARDROBE_ID_MAX_LEN, pw->equippedIds[s]);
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
        const WardrobeCatalogItem *cat = Wardrobe_GetCatalogItem(id);
        if (cat && Wardrobe_ItemSlot(cat) == (ModularSlot)s && PlayerWardrobe_HasItem(pw, id))
        {
            CopyStrBounded(pw->equippedIds[s], WARDROBE_ID_MAX_LEN, id);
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
// Persistence (Atomic Save / Single-Pass Load)
// -----------------------------------------------------------------------------

static const char *const s_slotKeys[MODULAR_SLOT_COUNT] = {
    [MODULAR_SLOT_BASE_BODY]   = "base_body",
    [MODULAR_SLOT_TORSO]       = "torso",
    [MODULAR_SLOT_LEGS]        = "legs",
    [MODULAR_SLOT_BOOTS]       = "boots",
    [MODULAR_SLOT_BRACERS]     = "bracers",
    [MODULAR_SLOT_HEADGEAR]    = "headgear",
    [MODULAR_SLOT_MASK]        = "mask",
    [MODULAR_SLOT_HAIR]        = "hair",
    [MODULAR_SLOT_EYEBROWS]    = "eyebrows",
    [MODULAR_SLOT_BEARD]       = "beard",
    [MODULAR_SLOT_WAIST]       = "waist",
    [MODULAR_SLOT_BACK]        = "back",
    [MODULAR_SLOT_WEAPON_R]    = "weapon_r",
    [MODULAR_SLOT_WEAPON_L]    = "weapon_l",
    [MODULAR_SLOT_FULL_OUTFIT] = "full_outfit",
    [MODULAR_SLOT_HEAD]        = "head"
};

static void EnsureParentDirectories(const char *filePath)
{
    if (!filePath || !*filePath) return;
    size_t len = strlen(filePath);
    if (len == 0 || len >= 512) return;

    char dirBuf[512];
    memcpy(dirBuf, filePath, len + 1);

    for (size_t i = 1; i < len; ++i)
    {
        if (dirBuf[i] == '/' || dirBuf[i] == '\\')
        {
#if defined(_WIN32)
            // Skip drive prefix like "C:/"
            if (i == 2 && dirBuf[1] == ':') continue;
#endif
            char saved = dirBuf[i];
            dirBuf[i] = '\0';
            if (dirBuf[0] != '\0' && !DirectoryExists(dirBuf))
            {
#if defined(_WIN32)
                (void)_mkdir(dirBuf);
#elif defined(__unix__) || defined(__APPLE__)
                (void)mkdir(dirBuf, 0755);
#endif
            }
            dirBuf[i] = saved;
        }
    }
}

static void JsonWriteString(FILE *f, const char *s, size_t cap)
{
    fputc('"', f);
    for (size_t i = 0; i < cap && s[i]; ++i)
    {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
        else if (c < 32u) fprintf(f, "\\u%04x", (unsigned)c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static void JsonWriteEquipment(FILE *f, const char ids[MODULAR_SLOT_COUNT][WARDROBE_ID_MAX_LEN])
{
    fputc('{', f);
    bool first = true;
    for (int s = 0; s < MODULAR_SLOT_COUNT; ++s)
    {
        if (!s_slotKeys[s]) continue;
        if (!first) fputc(',', f);
        first = false;
        fprintf(f, "\n    \"%s\": ", s_slotKeys[s]);
        JsonWriteString(f, ids[s], WARDROBE_ID_MAX_LEN);
    }
    fputs("\n  }", f);
}

bool PlayerWardrobe_SaveToFile(const PlayerWardrobe *pw, const char *filePath)
{
    if (!pw || !filePath || !*filePath || pw->unlockedCount < 0 || pw->unlockedCount > WARDROBE_MAX_COLLECTION)
        return false;

    size_t n = strlen(filePath);
    if (n > SIZE_MAX - 5) return false;
    char *temp = (char *)malloc(n + 5);
    if (!temp) return false;
    memcpy(temp, filePath, n);
    memcpy(temp + n, ".tmp", 5);

    EnsureParentDirectories(filePath);
    FILE *f = fopen(temp, "wb");
    if (!f)
    {
        free(temp);
        return false;
    }

    int safeActivePreset = (pw->activePresetIndex >= 0 && pw->activePresetIndex < WARDROBE_MAX_PRESETS)
        ? pw->activePresetIndex
        : 0;

    fputs("{\n  \"player_id\": ", f);
    JsonWriteString(f, pw->playerId, sizeof(pw->playerId));
    fputs(",\n  \"equipped\": ", f);
    JsonWriteEquipment(f, pw->equippedIds);
    fputs(",\n  \"unlocked\": [", f);
    for (int i = 0; i < pw->unlockedCount; ++i)
    {
        if (i) fputc(',', f);
        JsonWriteString(f, pw->unlockedIds[i], WARDROBE_ID_MAX_LEN);
    }
    fputs("],\n  \"presets\": [\n", f);
    for (int i = 0; i < WARDROBE_MAX_PRESETS; ++i)
    {
        if (i) fputs(",\n", f);
        fputs("  {\"name\": ", f);
        JsonWriteString(f, pw->presets[i].name, sizeof(pw->presets[i].name));
        fputs(", \"equipped\": ", f);
        JsonWriteEquipment(f, pw->presets[i].equippedIds);
        fputc('}', f);
    }
    fprintf(f, "\n  ],\n  \"active_preset\": %d\n}\n", safeActivePreset);

    bool ok = !ferror(f);
    if (fflush(f) != 0) ok = false;
    if (fclose(f) != 0) ok = false;
    if (ok)
    {
#if defined(_WIN32)
        ok = MoveFileExA(temp, filePath, 1ul /* REPLACE_EXISTING */ | 8ul /* WRITE_THROUGH */) != 0;
#else
        ok = (rename(temp, filePath) == 0);
#endif
    }
    if (!ok)
    {
        remove(temp);
        TraceLog(LOG_WARNING, "WARDROBE: Failed to save '%s'", filePath);
    }
    free(temp);
    return ok;
}

static bool Wardrobe_ReadEquipment(WardJson obj, PlayerWardrobe *pw,
                                   char ids[MODULAR_SLOT_COUNT][WARDROBE_ID_MAX_LEN], bool unlock)
{
    if (!obj.begin || *obj.begin != '{') return false;
    const char *cursor = NULL;
    char key[64];
    WardJson v;
    while (JsonNextMember(obj, &cursor, key, sizeof(key), &v))
    {
        ModularSlot s = ParseSlotName(key);
        if (!Wardrobe_ValidSlot(s)) continue;
        if (*v.begin == 'n') { ids[s][0] = '\0'; continue; }

        char id[WARDROBE_ID_MAX_LEN];
        if (!JsonReadString(v, id, sizeof(id))) return false;
        if (!*id) { ids[s][0] = '\0'; continue; }

        const WardrobeCatalogItem *cat = Wardrobe_GetCatalogItem(id);
        if (!cat || Wardrobe_ItemSlot(cat) != s)
        {
            TraceLog(LOG_WARNING, "WARDROBE: Skipping unavailable or wrong-slot item '%s'", id);
            continue;
        }
        if (!PlayerWardrobe_HasItem(pw, id) && (!unlock || !PlayerWardrobe_UnlockItem(pw, id)))
            continue;
        CopyStrBounded(ids[s], WARDROBE_ID_MAX_LEN, id);
    }
    return true;
}

static bool EquipFallbackBaseBody(PlayerWardrobe *pw)
{
    if (PlayerWardrobe_Equip(pw, "male_body_v5") || PlayerWardrobe_Equip(pw, "male_body"))
        return true;
    for (int i = 0; i < s_catalogCount; ++i)
    {
        if (Wardrobe_ItemSlot(&s_catalog[i]) == MODULAR_SLOT_BASE_BODY)
        {
            if (PlayerWardrobe_Equip(pw, s_catalog[i].id))
                return true;
        }
    }
    return false;
}

bool PlayerWardrobe_LoadFromFile(PlayerWardrobe *pw, const char *filePath)
{
    if (!pw || !filePath || !*filePath) return false;
    char *text = LoadFileText(filePath);
    if (!text) return false;

    WardJson root;
    if (!JsonRoot(text, &root) || *root.begin != '{')
    {
        UnloadFileText(text);
        return false;
    }

    WardJson player = {0}, equipped = {0}, unlocked = {0}, presets = {0}, activePreset = {0};
    {
        const char *rc = NULL;
        char rk[64];
        WardJson rv;
        while (JsonNextMember(root, &rc, rk, sizeof(rk), &rv))
        {
            if (strcmp(rk, "player_id") == 0)          player = rv;
            else if (strcmp(rk, "equipped") == 0)      equipped = rv;
            else if (strcmp(rk, "unlocked") == 0)      unlocked = rv;
            else if (strcmp(rk, "presets") == 0)       presets = rv;
            else if (strcmp(rk, "active_preset") == 0) activePreset = rv;
        }
    }

    if (!equipped.begin || *equipped.begin != '{' || (unlocked.begin && *unlocked.begin != '['))
    {
        UnloadFileText(text);
        return false;
    }

    PlayerWardrobe *next = (PlayerWardrobe *)malloc(sizeof(*next));
    if (!next)
    {
        UnloadFileText(text);
        return false;
    }

    Wardrobe_InitCatalog();
    memset(next, 0, sizeof(*next));
    CopyStrBounded(next->playerId, sizeof(next->playerId), "Player_1");
    for (int i = 0; i < WARDROBE_MAX_PRESETS; ++i)
        snprintf(next->presets[i].name, sizeof(next->presets[i].name), "Diện Mạo %d", i + 1);

    bool ok = !player.begin || JsonReadString(player, next->playerId, sizeof(next->playerId));

    if (unlocked.begin)
    {
        const char *p = NULL;
        WardJson v;
        while (ok && JsonNext(unlocked, &p, &v))
        {
            char id[WARDROBE_ID_MAX_LEN];
            if (!JsonReadString(v, id, sizeof(id)) || !Wardrobe_ValidId(id))
            {
                ok = false;
                break;
            }
            if (!PlayerWardrobe_HasItem(next, id) && !PlayerWardrobe_UnlockItem(next, id))
                ok = false;
        }
    }

    if (ok)
        ok = Wardrobe_ReadEquipment(equipped, next, next->equippedIds, true);

    if (ok && !next->equippedIds[MODULAR_SLOT_BASE_BODY][0])
    {
        if (!EquipFallbackBaseBody(next))
            ok = false;
    }

    // Best-effort unlock of newly added starter defaults if collection has space.
    if (ok)
    {
        static const char *const kStarterDefaults[] = {
            "male_body", "male_body_v5", "ao_giao_linh", "ao_tien_hiep", "quan_wuxia", "chien_hai_van_du"
        };
        for (size_t i = 0; i < sizeof(kStarterDefaults) / sizeof(kStarterDefaults[0]); ++i)
        {
            if (next->unlockedCount >= WARDROBE_MAX_COLLECTION) break;
            if (!PlayerWardrobe_HasItem(next, kStarterDefaults[i]))
                (void)PlayerWardrobe_UnlockItem(next, kStarterDefaults[i]);
        }
    }

    if (ok && presets.begin)
    {
        if (*presets.begin != '[')
        {
            ok = false;
        }
        else
        {
            const char *p = NULL;
            WardJson v;
            int i = 0;
            while (ok && JsonNext(presets, &p, &v))
            {
                if (i >= WARDROBE_MAX_PRESETS) break; // forward compatible with larger preset arrays
                if (*v.begin != '{') { ok = false; break; }
                WardJson name = {0}, eq = {0};
                const char *pc = NULL;
                char pk[64];
                WardJson pv;
                while (JsonNextMember(v, &pc, pk, sizeof(pk), &pv))
                {
                    if (strcmp(pk, "name") == 0) name = pv;
                    else if (strcmp(pk, "equipped") == 0) eq = pv;
                }
                if (name.begin && !JsonReadString(name, next->presets[i].name, sizeof(next->presets[i].name)))
                {
                    ok = false;
                    break;
                }
                memset(next->presets[i].equippedIds, 0, sizeof(next->presets[i].equippedIds));
                if (!Wardrobe_ReadEquipment(eq, next, next->presets[i].equippedIds, false))
                {
                    ok = false;
                    break;
                }
                ++i;
            }
            // Populate any missing trailing presets from active loadout.
            for (; ok && i < WARDROBE_MAX_PRESETS; ++i)
                memcpy(next->presets[i].equippedIds, next->equippedIds, sizeof(next->equippedIds));
        }
    }
    else if (ok)
    {
        for (int i = 0; i < WARDROBE_MAX_PRESETS; ++i)
            memcpy(next->presets[i].equippedIds, next->equippedIds, sizeof(next->equippedIds));
    }

    float active = 0.0f;
    if (ok && activePreset.begin && JsonFloat(activePreset, &active) &&
        active >= 0.0f && active < (float)WARDROBE_MAX_PRESETS && floorf(active) == active)
    {
        next->activePresetIndex = (int)active;
    }

    if (ok)
    {
        next->activeStance = PlayerWardrobe_GetCombatStance(next);
        *pw = *next;
    }

    free(next);
    UnloadFileText(text);
    return ok;
}

// -----------------------------------------------------------------------------
// Global Wardrobe State Implementation (Single-Threaded)
// -----------------------------------------------------------------------------

static PlayerWardrobe s_globalWardrobe;
static PlayerWardrobe s_globalCommitScratch;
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

    if (savePath && savePath[0] && strlen(savePath) < sizeof(s_globalSavePath))
    {
        CopyStrBounded(s_globalSavePath, sizeof(s_globalSavePath), savePath);
    }
    else if (savePath && savePath[0])
    {
        TraceLog(LOG_WARNING, "WARDROBE: Save path too long; using default path");
    }

    ModularInstance_Init(&s_globalModularInst, MODULAR_TIER_HERO);

    if (FileExists(s_globalSavePath))
    {
        if (!PlayerWardrobe_LoadFromFile(&s_globalWardrobe, s_globalSavePath))
        {
            TraceLog(LOG_WARNING, "WARDROBE: Save invalid; using defaults without overwriting original");
            PlayerWardrobe_Init(&s_globalWardrobe, "Hero_Player");
        }
    }
    else
    {
        PlayerWardrobe_Init(&s_globalWardrobe, "Hero_Player");
        if (s_globalPersistenceEnabled)
            PlayerWardrobe_SaveToFile(&s_globalWardrobe, s_globalSavePath);
    }

    if (!PlayerWardrobe_ApplyToInstance(&s_globalWardrobe, &s_globalModularInst))
        TraceLog(LOG_WARNING, "WARDROBE: Initial modular instance synchronization failed");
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
static bool Wardrobe_CommitGlobal(const PlayerWardrobe *next)
{
    if (!PlayerWardrobe_ApplyToInstance(next, &s_globalModularInst))
        return false;
    s_globalWardrobe = *next;
    if (!Wardrobe_SaveGlobal())
    {
        TraceLog(LOG_WARNING, "WARDROBE: Applied in memory, but saving failed");
        return false;
    }
    return true;
}

bool Wardrobe_EquipGlobal(const char *itemId)
{
    if (!s_globalWardrobeInitialized)
        Wardrobe_InitGlobal(WARDROBE_DEFAULT_SAVE_PATH);
    s_globalCommitScratch = s_globalWardrobe;
    return PlayerWardrobe_Equip(&s_globalCommitScratch, itemId) &&
           Wardrobe_CommitGlobal(&s_globalCommitScratch);
}

bool Wardrobe_UnequipGlobal(ModularSlot slot)
{
    if (!s_globalWardrobeInitialized)
        Wardrobe_InitGlobal(WARDROBE_DEFAULT_SAVE_PATH);
    s_globalCommitScratch = s_globalWardrobe;
    return PlayerWardrobe_Unequip(&s_globalCommitScratch, slot) &&
           Wardrobe_CommitGlobal(&s_globalCommitScratch);
}

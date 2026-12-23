// ui/ui_hub.h
// Global Game Hub & Preparation UI:
//   - Main Screen: Open World locations and Dual-Boss PvP
//   - Global Modal (3 Tabs):
//       1. Tàng Kinh Các (Select 5 Combat Skills + View Lv.1..10)
//       2. Tiệm Đổi Thưởng Dã Tẩu (Buy Skills & Gear with Gold / Points)
//       3. Tủ Đồ 3D (Opens UI_Wardrobe)
#ifndef UI_HUB_H
#define UI_HUB_H

#include <stdbool.h>

typedef enum {
    UI_HUB_ACT_NONE = 0,
    UI_HUB_ACT_NEW_GAME,         // First-time or confirmed new journey -> SCREEN_CHAR_CREATE
    UI_HUB_ACT_CONTINUE_STORY,   // Resume Bãi Dâu / Lam Kinh story or last realm
    UI_HUB_ACT_EXPLORE_REALM,    // outParam = Open World location ID
    UI_HUB_ACT_PVP_1V1,          // Song Linh Ho Phap 1v1
    UI_HUB_ACT_PVP_2V2,          // Song Linh Ho Phap 2v2
    UI_HUB_ACT_HOST_ONLINE,
    UI_HUB_ACT_JOIN_ONLINE,
    UI_HUB_ACT_OPEN_DEV,         // Opens discrete Phòng Thử Nghiệm drawer
    UI_HUB_ACT_SANDBOX,
    UI_HUB_ACT_VFX_TESTER,
    UI_HUB_ACT_EXIT
} UIHubAction;

// IDs 0 through 4 remain the elemental realms.
enum {
    UI_HUB_LOCATION_LAM_KINH = 5,
    UI_HUB_LOCATION_LAM_KINH_CITADEL = 6,
    UI_HUB_LOCATION_NUI_MAT_RONG = 7,
    UI_HUB_LOCATION_CO_LOA = 8,
    UI_HUB_LOCATION_DO_BAN = 9,
    UI_HUB_LOCATION_GIA_DINH = 10,
    UI_HUB_LOCATION_HO_CITADEL = 11
};

void UI_Hub_Init(void);
void UI_Hub_OpenModal(int initialTab); // 0=Vo Hoc 5 O, 1=Tiem Da Tau
void UI_Hub_CloseModal(void);
bool UI_Hub_IsModalOpen(void);

// Main menu hub screen: draws mode cards, currencies, global prep buttons.
// Returns action + optional Open World location ID in *outParam.
UIHubAction UI_Hub_UpdateDrawMain(int *outParam, char *joinCodeBuf, int joinCodeMax, const char *statusMsg);

// Global prep modal (can be drawn over Main Menu or inside Explore/Lobby).
void UI_Hub_UpdateDrawModal(void);

#endif // UI_HUB_H

// ui/ui_dev_drawer.h
// Discrete "Phòng Thử Nghiệm (Dev)" overlay drawer ([F12] or corner pill).
// Preserves 100% of existing test pages, 12 free-roam maps, MOBA bypass,
// Sandbox, VFX Tester, Ep.1-14 story jumps, and first-time / Ch.1 state toggles
// without cluttering the real player-facing Title Screen or HUD.
#ifndef UI_DEV_DRAWER_H
#define UI_DEV_DRAWER_H

#include <stdbool.h>

typedef enum {
    UI_DEV_ACT_NONE = 0,
    UI_DEV_ACT_EXPLORE_LOCATION, // outParam = UI_HUB_LOCATION_* or realm 0..4
    UI_DEV_ACT_JUMP_EPISODE,     // outParam = 1..14
    UI_DEV_ACT_MOBA_1V1,
    UI_DEV_ACT_MOBA_2V2,
    UI_DEV_ACT_BOSS_CLASSIC,
    UI_DEV_ACT_HOST_ONLINE,
    UI_DEV_ACT_JOIN_ONLINE,
    UI_DEV_ACT_SANDBOX,
    UI_DEV_ACT_VFX_TESTER,
    UI_DEV_ACT_OPEN_CHAR_CREATE,
    UI_DEV_ACT_OPEN_REAL_TITLE,  // Launches SCREEN_MAIN_MENU (live 3D Bãi Dâu)
    UI_DEV_ACT_RETURN_TEST_HUB,  // Returns from Title / Game to SCREEN_TEST_HUB
    UI_DEV_ACT_EXIT
} UIDevAction;

void        UI_DevDrawer_Toggle(void);
void        UI_DevDrawer_Open(void);
void        UI_DevDrawer_Close(void);
bool        UI_DevDrawer_IsOpen(void);

// Controls visibility of in-game F5-F8 debug hotkeys & bottom dev bar.
bool        UI_DevDrawer_IsDevHudEnabled(void);
void        UI_DevDrawer_SetDevHudEnabled(bool enabled);

// Full-screen 4-choice boot screen (Open World / MOBA / Skill Test / VFX Test).
// Does not preload any 3D map so startup is instant.
UIDevAction UI_DevDrawer_UpdateDrawHome(int *outParam, char *joinCodeBuf,
                                        int joinCodeMax, const char *statusMsg);

// Draws the [F12] overlay drawer when open and returns any triggered test action.
UIDevAction UI_DevDrawer_UpdateDraw(int *outParam);

#endif // UI_DEV_DRAWER_H

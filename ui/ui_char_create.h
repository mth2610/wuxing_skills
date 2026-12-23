// ui/ui_char_create.h
// Live 3D First-Time Character Creation Screen ("Khai Danh Tân Hiệp — Làng Bãi Dâu"):
//   - UTF-8 Vietnamese player name input (+ curated suggestion chips)
//   - Gender toggle (male_body.glb / female_body.glb)
//   - Face / Look customization using existing 3D assets (6 presets, 2 hairstyles,
//     6 eyebrow meshes, 6 beard meshes) with zoomed-in 3D head pedestal camera lerp
//   - Direct BeginMode3D rendering (zero nested BeginTextureMode — rlvk Vulkan safe)
#ifndef UI_CHAR_CREATE_H
#define UI_CHAR_CREATE_H

#include "character/player_profile.h"
#include <stdbool.h>

typedef enum {
    UI_CHAR_CREATE_NONE = 0,
    UI_CHAR_CREATE_BACK,
    UI_CHAR_CREATE_CONFIRM
} UICharCreateAction;

void UI_CharCreate_Open(bool allowBack);
void UI_CharCreate_Close(void);
void UI_CharCreate_Shutdown(void);
void UI_CharCreate_DebugSetView(bool isFemale, const char *hairId, int hairColorIdx,
                                bool closeUp, float yaw, int lightMood);
void UI_CharCreate_DebugSetGroom(const char *eyebrowId, const char *beardId);

// Call once per frame inside BeginDrawing()..EndDrawing() when SCREEN_CHAR_CREATE is active.
// Renders the 3D stage directly via BeginMode3D/EndMode3D, then draws the 2D UI overlay.
// On UI_CHAR_CREATE_CONFIRM, commits PlayerProfile identity and global PlayerWardrobe look.
UICharCreateAction UI_CharCreate_UpdateDraw(float dt);

#endif // UI_CHAR_CREATE_H

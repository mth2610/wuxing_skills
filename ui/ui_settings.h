// ui/ui_settings.h
// Dedicated Wuxia Graphics Settings Modal (Presets + Fine-grained AAA controls).
// Accessible from Main Menu, Test Hub, In-Game top-right Gear medallion, and ESC Pause overlay.
#ifndef UI_SETTINGS_H
#define UI_SETTINGS_H

#include <stdbool.h>

void UI_Settings_Open(void);
void UI_Settings_OpenTab(int tabIndex); // 0=Hiển Thị, 1=Ánh Sáng, 2=Hậu Kỳ
void UI_Settings_Close(void);
void UI_Settings_Toggle(void);
bool UI_Settings_IsOpen(void);

// Draws the modal overlay when open (returns true while open and consuming input).
// `liveSceneBehind`: uses a lighter translucent scrim so players see live 3D updates behind the panel.
bool UI_Settings_UpdateDraw(bool liveSceneBehind);

#endif // UI_SETTINGS_H

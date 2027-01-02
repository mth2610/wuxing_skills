// ui/ui_theme.h
// Shared "Where Winds Meet" (Sumi-Ink Wash, Xuan Silk & Antique Bronze) UI Theme & Primitives.
// Unified immediate-mode widget toolkit for both PC & Mobile (Touch) layouts.
#ifndef UI_THEME_H
#define UI_THEME_H

#include "raylib.h"
#include <stdbool.h>

// Warm Sumi-Ink, Smoked Xuan Silk & Antique Bronze Palette
#define WUXIA_INK_VOID      ((Color){ 9, 8, 7, 255 })
#define WUXIA_BG_PANEL      ((Color){ 15, 14, 12, 226 })
#define WUXIA_BG_PANEL_TOP  ((Color){ 27, 23, 19, 236 })
#define WUXIA_BG_CARD       ((Color){ 23, 20, 17, 178 })
#define WUXIA_BG_CARD_HOV   ((Color){ 42, 35, 27, 220 })
#define WUXIA_GOLD          ((Color){ 200, 168, 110, 255 })
#define WUXIA_GOLD_BRIGHT   ((Color){ 232, 208, 158, 255 })
#define WUXIA_GOLD_DIM      ((Color){ 139, 114, 74, 178 })
#define WUXIA_BRONZE_DEEP   ((Color){ 74, 59, 40, 255 })
#define WUXIA_PARCHMENT     ((Color){ 217, 206, 184, 255 })
#define WUXIA_JADE          ((Color){ 116, 168, 147, 255 })
#define WUXIA_CRIMSON       ((Color){ 184, 68, 56, 255 })
#define WUXIA_CINNABAR_DARK ((Color){ 110, 36, 30, 255 })
#define WUXIA_AZURE         ((Color){ 123, 160, 184, 255 })
#define WUXIA_TEXT_PRIMARY  ((Color){ 239, 230, 213, 255 })
#define WUXIA_TEXT_MUTED    ((Color){ 168, 158, 142, 232 })
#define WUXIA_BORDER_SUBTLE ((Color){ 124, 109, 86, 110 })

// --- Responsive Layout & Input Context ---
typedef struct {
    float     screenW;
    float     screenH;
    float     scale;           // clamped screenH / 720.0f (0.78 .. 1.45)
    Rectangle safeRect;        // respects Android top-84px gesture zone & screen margins
    bool      isTouchMode;     // true on Android or when touch controls are enabled
    Vector2   pointerPos;
    bool      pointerPressed;
    bool      pointerDown;
    bool      pointerReleased;
    bool      pointerConsumed; // true if any UI widget captured the pointer this frame
} WuxiaUIContext;

// Procedural Calligraphic Atlas Icons (crisp supersampled straight-alpha masks)
typedef enum {
    WUXIA_ICON_NONE = 0,
    WUXIA_ICON_SWORD,          // Basic attack / Kiếm Pháp
    WUXIA_ICON_FIST,           // Quyền Cước
    WUXIA_ICON_BAG,            // Hành Trang / Tủ Đồ
    WUXIA_ICON_SCROLL,         // Võ Học / Tàng Kinh Các
    WUXIA_ICON_SHOP,           // Tiệm Dã Tẩu
    WUXIA_ICON_COMPASS,        // Khám Phá / Gió Dẫn Lối
    WUXIA_ICON_CROSSED_SWORDS, // Đấu Trường PvP
    WUXIA_ICON_LOTUS,          // Thiền Định
    WUXIA_ICON_WIND_BOOT,      // Khinh Công / Né
    WUXIA_ICON_POTION,         // Đan Dược
    WUXIA_ICON_SHIELD_PK,      // Chế độ PK
    WUXIA_ICON_SPARK_EVENT,    // Kỳ Ngộ / Boss
    WUXIA_ICON_CHAT,           // Giao Lưu
    WUXIA_ICON_MIC,            // Đàm Thoại
    WUXIA_ICON_GEAR,           // Cài Đặt / Đồ Họa
    WUXIA_ICON_CLOSE,          // Đóng
    WUXIA_ICON_LOCK,           // Khóa
    WUXIA_ICON_EYE             // Ẩn/Hiện HUD (Immersive Mode)
} WuxiaIconId;

void WuxiaUI_Init(void);
void WuxiaUI_Shutdown(void);
Font WuxiaUI_GetFont(void);
Font WuxiaUI_GetFontForSize(float fontSize, bool isTitle);

// Per-frame responsive context (call at start of UI/HUD pass)
void                  WuxiaUI_BeginFrame(bool isTouchMode);
const WuxiaUIContext *WuxiaUI_GetContext(void);
bool                  WuxiaUI_IsPointerConsumed(void);
void                  WuxiaUI_ConsumePointer(void);

// Crisp anti-aliased Vietnamese text with soft warm sumi-ink shadow
void  WuxiaUI_DrawText(const char *text, float x, float y, float fontSize, Color color);
void  WuxiaUI_DrawTextMedium(const char *text, float x, float y, float fontSize, Color color);
void  WuxiaUI_DrawTextTitle(const char *text, float x, float y, float fontSize, Color color);
void  WuxiaUI_DrawTextCentered(const char *text, Rectangle bounds, float fontSize, Color color);
void  WuxiaUI_DrawTextTitleCentered(const char *text, Rectangle bounds, float fontSize, Color color);
void  WuxiaUI_DrawTextRight(const char *text, float rightX, float y, float fontSize, Color color);
void  WuxiaUI_DrawTextWrapped(const char *text, Rectangle bounds, float fontSize, Color color, float lineSpacing);
float WuxiaUI_MeasureText(const char *text, float fontSize);
float WuxiaUI_MeasureTextTitle(const char *text, float fontSize);

// Tactile Sumi-Ink / Xuan-Silk Textures & Backdrops
void WuxiaUI_DrawBackdropWash(float alpha);
void WuxiaUI_DrawPaperOverlay(Rectangle r, float alpha);
void WuxiaUI_DrawRadialSpotlight(Vector2 center, float radiusX, float radiusY, Color tint);
void WuxiaUI_DrawBrushHighlight(Rectangle r, Color tint);
void WuxiaUI_DrawHairlineDivider(float x, float y, float width, Color color, bool fadeBoth);
void WuxiaUI_DrawListRowBg(Rectangle r, Color accent, bool selected, bool hovered, bool alternate);

// Signature Wuxia translucent ink-wash panel with paper grain, hairline border & huiwen corner filigree
void WuxiaUI_DrawPanel(Rectangle r, Color accent, bool withCorners);
void WuxiaUI_DrawPanelAlpha(Rectangle r, Color accent, bool withCorners, float bgAlpha);

// "Where Winds Meet" decorative primitives
void WuxiaUI_DrawSpecularRule(float x, float y, float width, Color accent, bool withCenterStar);
void WuxiaUI_DrawKeycap(float x, float y, const char *keyText, bool highlighted);
void WuxiaUI_DrawIcon(WuxiaIconId icon, Vector2 center, float radius, Color color);
void WuxiaUI_DrawDiamond(Vector2 center, float radius, Color fill, Color border);
void WuxiaUI_DrawRibbon(Rectangle r, Color accent);
void WuxiaUI_DrawCompassBezel(Vector2 center, float radius, Color tint);

// Reusable WWM Components (shared between PC & Mobile)
void WuxiaUI_DrawGradientScrim(Rectangle r, Color color, bool fadeRight);
bool WuxiaUI_DrawButton(Rectangle r, const char *label, Color accent, bool active, float fontSize);
bool WuxiaUI_DrawUnderlineTab(Rectangle r, const char *label, Color accent, bool active, float fontSize);
bool WuxiaUI_DrawMenuRow(Rectangle r, WuxiaIconId icon, const char *title,
                         const char *subtitle, const char *hotkey,
                         Color accent, bool featured, bool locked);
void WuxiaUI_DrawSectionHeader(float x, float y, float width, const char *title);
bool WuxiaUI_DrawFeatureTile(Rectangle r, WuxiaIconId icon, const char *title,
                             const char *subtitle, const char *hotkey,
                             Color accent, bool featured, bool locked);
bool WuxiaUI_DrawIconPill(Rectangle r, WuxiaIconId icon, const char *label,
                          const char *hotkey, Color accent, bool active);
bool WuxiaUI_DrawMedallionButton(Vector2 center, float radius, WuxiaIconId icon,
                                 const char *label, const char *hotkey,
                                 Color accent, bool active);
typedef struct {
    Vector2 center;
    float radius;
    WuxiaIconId icon;
    const char *label;
    const char *hotkey;
    Color accent;
    bool active;
} WuxiaMedallionSpec;
int  WuxiaUI_DrawMedallionBatch(const WuxiaMedallionSpec *items, int count);
bool WuxiaUI_DrawTagChip(Rectangle r, const char *text, Color accent, bool active);
int  WuxiaUI_DrawSegmentedRow(Rectangle row, const char *label, const char *hint,
                              const char *const *options, int optionCount,
                              int selectedIndex, Color accent, bool locked, bool alternate);
bool WuxiaUI_DrawToggleRow(Rectangle row, const char *label, const char *hint,
                           bool value, Color accent, bool locked, bool alternate);
bool WuxiaUI_DrawSkillNode(Vector2 center, float radius, WuxiaIconId icon,
                           const char *shortLabel, const char *hotkey,
                           Color elemColor, bool ready, bool active,
                           float cooldownRemain, float cooldownTotal, bool isDiamond);
typedef struct {
    Vector2 center;
    float radius;
    WuxiaIconId icon;
    const char *shortLabel;
    const char *hotkey;
    Color elemColor;
    bool ready;
    bool active;
    float cooldownRemain;
    float cooldownTotal;
    bool isDiamond;
    bool drawBuffHalo;
    float buffHaloAlpha;
} WuxiaSkillNodeSpec;
int  WuxiaUI_DrawSkillNodeBatch(const WuxiaSkillNodeSpec *items, int count);

// HUD exclusion rects so 3D projected world labels never collide with corner HUDs
void WuxiaUI_SetHudExclusionRects(const Rectangle *rects, int count);
bool WuxiaUI_IsPointInHudExclusion(Vector2 pt);

// Crisp resource bars
void WuxiaUI_DrawResourceBar(Rectangle r, float ratio, Color fillTop, Color fillBot, Color border,
                             const char *label, float fontSize);
void WuxiaUI_DrawSleekBar(Rectangle r, float ratio, float trailRatio,
                          Color fillStart, Color fillEnd, bool slanted);

// Production Title / CharCreate / Narrative widgets
void WuxiaUI_DrawLineQuad(Vector2 a, Vector2 b, float thick, Color col);
bool WuxiaUI_DrawTextInputUtf8(Rectangle r, char *buf, int bufCap, int maxChars,
                               bool focused, const char *placeholder);
void WuxiaUI_DrawSpeakerMedallion(Vector2 center, float radius, const char *speakerName, Color accent);
void WuxiaUI_DrawAmbientMotes(float timeSec, int count, Color tint);
void WuxiaUI_DrawInkSeal(Vector2 center, float radius, const char *label, Color sealColor);

#endif // UI_THEME_H
